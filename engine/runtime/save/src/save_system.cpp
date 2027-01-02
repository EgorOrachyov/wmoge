// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/save/save_system.hpp>

#include <wmoge/config/settings.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/path.hpp>
#include <wmoge/jobs/job_registry.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/save/save_settings.generated.hpp>

#include <algorithm>
#include <cstring>
#include <thread>

#include "log_internal.hpp"
#include "save_file_internal.hpp"

namespace wmoge::save {

    namespace {

        constexpr StringView EXTENSION     = ".wgsave";
        constexpr usize      MAX_AUTOSAVES = 16; ///< Largest value of the setting.

        bool is_valid_slot_name(StringView name) noexcept {
            const auto is_valid = [](char c) {
                return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
            };
            return !name.empty() && name.size() <= MAX_SLOT_NAME && std::ranges::all_of(name, is_valid);
        }

        template<usize N>
        void write_text(char (&target)[N], const FixedString<N>& text) noexcept {
            std::memcpy(target, text.data(), text.size());
        }

        template<usize N>
        void read_text(const char (&source)[N], FixedString<N>& text) noexcept {
            const void* const end = std::memchr(source, 0, N);
            text.assign({source, end ? static_cast<usize>(static_cast<const char*>(end) - source) : N});
        }

        void read_header(const detail::FileHeader& header, SaveSlot& slot) noexcept {
            slot.number       = header.number;
            slot.date         = header.date;
            slot.play_time    = header.play_time;
            slot.game_version = header.game_version;
            read_text(header.game, slot.game);
            read_text(header.build, slot.build);
            read_text(header.scene, slot.scene);
            read_text(header.title, slot.title);
        }

        SlotName get_autosave_name(u32 index) noexcept {
            return format<MAX_SLOT_NAME>("autosave_{}", index + 1);
        }

        /** @brief Autosaves have room of their own, so they never displace a manual save. */
        bool is_autosave_name(StringView name) noexcept {
            for (u32 i = 0; i < MAX_AUTOSAVES; ++i) {
                if (get_autosave_name(i) == name) {
                    return true;
                }
            }

            return false;
        }

    } // namespace

    SaveSystem::SaveSystem(
        Allocator&              allocator,
        io::FileSystem&         files,
        io::AsyncIo&            async_io,
        jobs::JobSystem&        jobs,
        jobs::JobRegistry&      frame_jobs,
        const config::Settings& settings
    ) noexcept
        : m_allocator(allocator),
          m_files(files),
          m_async_io(async_io),
          m_jobs(jobs),
          m_frame_jobs(frame_jobs),
          m_settings(settings),
          m_sections(allocator),
          m_slots(allocator),
          m_requests(allocator),
          m_loaded(allocator),
          m_file(allocator),
          m_data(allocator),
          m_workspace(allocator) {}

    SaveSystem::~SaveSystem() {
        shutdown();
    }

    Status SaveSystem::initialize(const SaveSystemDesc& desc) noexcept {
        WG_VERIFY(m_block.empty(), "The save system is already initialized");
        if (!desc.capture_size || !desc.max_sections || !desc.max_slots || !m_game.try_assign(desc.game)
            || !m_build.try_assign(desc.build) || !m_folder.try_assign(desc.folder)
            || !io::is_valid_path(desc.folder)) {
            WG_LOG_ERROR(LOG_SAVE, "invalid description of the save system");
            return StatusCode::InvalidArgument;
        }

        m_game_version = desc.game_version;
        m_max_slots    = desc.max_slots;
        m_assets       = desc.assets;
        WG_TRY(m_tasks.initialize({.allocator = m_allocator, .capacity = 1}));
        WG_TRY(m_io_results.initialize({.allocator = m_allocator, .capacity = 1}));
        WG_TRY(m_sections.try_reserve(desc.max_sections, WG_ALLOC_META("save sections")));
        WG_TRY(m_slots.try_reserve(usize{desc.max_slots} + MAX_AUTOSAVES, WG_ALLOC_META("save slots")));
        WG_TRY(m_requests.try_reserve(MAX_REQUESTS, WG_ALLOC_META("save requests")));

        void* const block =
            m_allocator.try_allocate(desc.capture_size, Allocator::DEFAULT_ALIGNMENT, WG_ALLOC_META("save capture"));
        if (!block) {
            return StatusCode::OutOfMemory;
        }

        m_block = {static_cast<byte*>(block), desc.capture_size};
        m_memory.set_block(m_block);
        WG_TRY(refresh_slots());
        WG_TRY(m_frame_jobs.add_main_thread(
            "update_saves"_sid,
            [](jobs::JobContext&, void* data) { static_cast<SaveSystem*>(data)->update(); },
            {.data = this}
        ));
        return m_frame_jobs.add_parallel(
            "capture_save"_sid,
            [](jobs::JobContext& context, void* data) {
                for (u32 i = context.get_range().begin; i < context.get_range().end; ++i) {
                    static_cast<SaveSystem*>(data)->capture(i);
                }
            },
            {.count = [](void* data) { return static_cast<const SaveSystem*>(data)->get_capture_count(); },
             .data  = this}
        );
    }

    void SaveSystem::shutdown() noexcept {
        if (m_block.empty()) {
            return;
        }

        WG_VERIFY(!m_block_count, "A SaveBlock outlives the save system");
        drop_requests();
        close();
        wait_for_encoding();
        while (m_state != State::Idle) {
            submit_work();
            if (!m_is_submitted) {
                std::this_thread::yield();
            }

            m_tasks.drain([this](const jobs::Completion& completion) { finish_task(completion.status); });
            m_io_results.drain([this](const io::Completion& completion) { finish_request(completion); });
        }

        m_file.release();
        m_data.release();
        m_workspace.release();
        m_loaded.release();
        m_allocator.deallocate(m_block.data());
        m_block = {};
        m_memory.set_block({});
    }

    Status SaveSystem::add_section(SaveSection& section) noexcept {
        WG_VERIFY(m_state == State::Idle, "Sections must be added during initialization");
        const StringView name    = section.get_name();
        const auto       id      = StringId::from_string(name);
        const auto       is_same = [&](const Entry& entry) { return entry.name == id; };
        if (name.empty() || std::ranges::any_of(m_sections, is_same)) {
            WG_LOG_ERROR(LOG_SAVE, "save section '{}' has no name or exists twice", name);
            return StatusCode::InvalidArgument;
        }

        if (m_sections.full()) {
            return StatusCode::OutOfCapacity;
        }

        m_sections.push_back({.section = &section, .name = id, .version = section.get_version(), .snapshot = {}});
        return StatusCode::Ok;
    }

    void SaveSystem::remove_section(SaveSection& section) noexcept {
        wait_for_encoding();
        for (usize i = 0; i < m_sections.size(); ++i) {
            if (m_sections[i].section == &section) {
                m_sections[i] = m_sections.back();
                m_sections.pop_back();
                return;
            }
        }
    }

    void SaveSystem::request_autosave() noexcept {
        m_is_autosave_waiting = true;
    }

    Status SaveSystem::request_save(StringView slot, const SaveRequest& request) noexcept {
        Request copy;
        if (!is_valid_slot_name(slot) || !copy.title.try_assign(request.title)) {
            return StatusCode::InvalidArgument;
        }

        if (m_block_count || get_status().state >= SaveState::Opening) {
            return StatusCode::AccessDenied;
        }

        copy.slot = SlotName(slot);
        for (Request& waiting : m_requests) {
            if (waiting.slot == slot) {
                waiting = copy;
                return StatusCode::Ok;
            }
        }

        if (m_requests.full() || !has_room(slot)) {
            return StatusCode::OutOfCapacity;
        }

        m_requests.push_back(copy);
        return StatusCode::Ok;
    }

    void SaveSystem::set_progress(StringView scene, f64 play_time) noexcept {
        m_scene.assign(scene);
        m_play_time = play_time;
    }

    Status SaveSystem::open(StringView slot) noexcept {
        if (!is_valid_slot_name(slot)) {
            return StatusCode::InvalidArgument;
        }

        if (!find_slot(slot) && !is_requested(slot) && !(is_saving() && m_target.name == slot)) {
            return StatusCode::NotFound;
        }

        close();
        m_open_name.assign(slot);
        m_is_open_waiting = true;
        return StatusCode::Ok;
    }

    Status SaveSystem::open_newest() noexcept {
        if (!find_newest() && m_requests.empty() && !is_saving()) {
            return StatusCode::NotFound;
        }

        close();
        m_open_name.clear();
        m_is_open_waiting = true;
        return StatusCode::Ok;
    }

    void SaveSystem::close() noexcept {
        m_is_open_waiting = false;
        if (m_state == State::Open) {
            m_state = State::Idle;
            m_loaded.clear();
        } else if (m_state >= State::OpeningFile) {
            m_is_cancelled = true;
        }
    }

    Status SaveSystem::load() noexcept {
        if (m_state != State::Open) {
            return StatusCode::InvalidArgument;
        }

        drop_requests();
        for (const detail::LoadedSection& loaded : m_loaded) {
            const auto is_owner = [&](const Entry& entry) { return entry.name == loaded.name; };
            if (std::ranges::none_of(m_sections, is_owner)) {
                WG_LOG_WARNING(LOG_SAVE, "section {} of '{}' has no owner and is skipped", loaded.name, m_target.name);
            }
        }

        Status status;
        for (const Entry& entry : m_sections) {
            const auto  is_same = [&](const detail::LoadedSection& loaded) { return loaded.name == entry.name; };
            const auto* loaded  = std::ranges::find_if(m_loaded, is_same);
            if (loaded == m_loaded.end()) {
                entry.section->reset();
                continue;
            }

            m_memory.reset();
            SaveReader reader(loaded->data, m_memory, m_assets);
            status = loaded->version > entry.version ? Status(StatusCode::VersionMismatch)
                                                     : entry.section->decode(reader, loaded->version);
            if (status) {
                status = reader.get_status();
            }

            if (!status) {
                WG_LOG_ERROR(
                    LOG_SAVE,
                    "cannot load section '{}' of '{}': {}",
                    entry.section->get_name(),
                    m_target.name,
                    status
                );
                break;
            }
        }

        close();
        m_is_game_running = status.is_ok();
        m_last_save_time  = Clock::now();
        if (status) {
            m_scene     = m_target.scene;
            m_play_time = m_target.play_time;
        }

        return status;
    }

    void SaveSystem::reset() noexcept {
        drop_requests();
        close();
        for (const Entry& entry : m_sections) {
            entry.section->reset();
        }

        m_scene.clear();
        m_play_time       = 0.0;
        m_is_game_running = true;
        m_last_save_time  = Clock::now();
    }

    Status SaveSystem::refresh_slots() noexcept {
        m_slots.clear();
        u32          manual_count = 0;
        const Status status       = m_files.enumerate(m_folder, [&](const io::FolderEntry& entry) {
            if (entry.info.type != io::FileType::File || !entry.name.ends_with(EXTENSION)) {
                return;
            }

            const StringView name = entry.name.substr(0, entry.name.size() - EXTENSION.size());
            if (!is_valid_slot_name(name)) {
                return;
            }

            if (!is_autosave_name(name) && ++manual_count > m_max_slots) {
                WG_LOG_WARNING(LOG_SAVE, "too many save files, '{}' is ignored", name);
                return;
            }

            m_slots.emplace_back().name.assign(name);
        });
        if (!status && status != StatusCode::NotFound) {
            return status;
        }

        for (SaveSlot& slot : m_slots) {
            slot = read_slot(slot.name);
        }

        return StatusCode::Ok;
    }

    SaveStatus SaveSystem::get_status() const noexcept {
        SaveState state = SaveState::Idle;
        if (m_is_open_waiting || (m_state >= State::OpeningFile && m_state < State::Open && !m_is_cancelled)) {
            state = SaveState::Opening;
        } else if (m_state == State::Open) {
            state = SaveState::Open;
        } else if (m_is_autosave_waiting || !m_requests.empty() || is_saving()) {
            state = SaveState::Saving;
        }

        return {.state = state, .last_save = m_last_save, .last_open = m_last_open};
    }

    void SaveSystem::update() noexcept {
        collect_results();
        start_waiting_work();
        submit_work();
        m_is_deferred = false;
    }

    u32 SaveSystem::get_capture_count() const noexcept {
        const bool is_needed = m_state == State::Capturing && !m_captured_count.load(std::memory_order_relaxed);
        return is_needed ? static_cast<u32>(m_sections.size()) : 0;
    }

    void SaveSystem::capture(u32 section) noexcept {
        WG_VERIFY(m_state == State::Capturing);
        Entry& entry = m_sections[section];
        entry.section->capture(entry.snapshot);
        m_captured_count.fetch_add(1, std::memory_order_release);
    }

    void SaveSystem::start_waiting_work() noexcept {
        if (m_state != State::Idle) {
            return;
        }

        // Saves requested before `open` belong to the running game, so they come first.
        if (!m_requests.empty() && !m_block_count) {
            const Request request = m_requests[0];
            std::ranges::move(m_requests.begin() + 1, m_requests.end(), m_requests.begin());
            m_requests.pop_back();
            start_save(request.slot, request.title);
            return;
        }

        if (m_is_open_waiting) {
            const SaveSlot* const slot = m_open_name.empty() ? find_newest() : find_slot(m_open_name);
            if (!slot && (m_open_name.empty() ? !m_requests.empty() : is_requested(m_open_name))) {
                return; // A SaveBlock delays the save that creates this file.
            }

            m_is_open_waiting = false;
            m_opens_newest    = m_open_name.empty();
            if (!slot) {
                m_last_open = StatusCode::NotFound;
                return;
            }

            m_target       = *slot;
            m_state        = State::OpeningFile;
            m_is_cancelled = false;
            return;
        }

        const u32 count = m_settings.get<SaveSettings>().autosave_count;
        if (!count) {
            m_is_autosave_waiting = false;
        } else if ((m_is_autosave_waiting || is_autosave_due()) && !m_block_count && !m_is_deferred) {
            m_is_autosave_waiting = false;
            start_save(choose_autosave_slot(), {});
        }
    }

    void SaveSystem::start_save(StringView slot, StringView title) noexcept {
        u64 number = 0;
        for (const SaveSlot& existing : m_slots) {
            number = std::max(number, existing.number);
        }

        const auto now        = std::chrono::system_clock::now().time_since_epoch();
        m_target              = {};
        m_target.number       = number + 1;
        m_target.date         = std::chrono::duration_cast<std::chrono::seconds>(now).count();
        m_target.play_time    = m_play_time;
        m_target.game_version = m_game_version;
        m_target.game         = m_game;
        m_target.build        = m_build;
        m_target.scene        = m_scene;
        m_target.name.assign(slot);
        m_target.title.assign(title);

        m_memory.reset();
        for (Entry& entry : m_sections) {
            entry.snapshot = SaveSnapshot(m_memory, m_assets);
        }

        m_captured_count = 0;
        m_state          = State::Capturing;
    }

    SlotName SaveSystem::choose_autosave_slot() const noexcept {
        const u32 count  = std::min<u32>(m_settings.get<SaveSettings>().autosave_count, MAX_AUTOSAVES);
        SlotName  result = get_autosave_name(0);
        u64       oldest = ~u64{0};
        for (u32 i = 0; i < count; ++i) {
            const SlotName name = get_autosave_name(i);
            const auto* found = std::ranges::find_if(m_slots, [&](const SaveSlot& slot) { return slot.name == name; });
            if (found != m_slots.end() && found->status == StatusCode::CorruptData) {
                return name;
            }

            const u64 number = found == m_slots.end() ? 0 : found->number;
            if (number < oldest) {
                oldest = number;
                result = name;
            }
        }

        return result;
    }

    bool SaveSystem::is_autosave_due() const noexcept {
        const f32 interval = m_settings.get<SaveSettings>().autosave_interval;
        return m_is_game_running && interval > 0.0f
               && std::chrono::duration<f64>(Clock::now() - m_last_save_time).count() >= f64{interval};
    }

    void SaveSystem::submit_work() noexcept {
        if (m_state == State::Capturing && m_captured_count.load(std::memory_order_acquire) == m_sections.size()) {
            if (m_memory.is_exhausted()) {
                finish_save(StatusCode::OutOfMemory);
                return;
            }

            m_state = State::Encoding;
        }

        if (m_is_submitted || m_state < State::Encoding || m_state == State::Open) {
            return;
        }

        if (m_is_cancelled) {
            m_is_cancelled = false;
            m_state        = State::Idle;
            close_file();
            return;
        }

        const Status status = submit_step();
        if (status == StatusCode::OutOfCapacity) {
            return; // Other requests use all slots. The next update tries again.
        }

        m_is_submitted = status.is_ok();
        if (!status) {
            if (m_state <= State::Writing) {
                finish_save(status);
            } else {
                close_file();
                finish_open(status);
            }
        }
    }

    Status SaveSystem::submit_step() noexcept {
        switch (m_state) {
            case State::Encoding:
                return m_jobs.submit(
                    jobs::TaskDesc{
                        .function = [](jobs::JobContext& context,
                                       void*             data) { static_cast<SaveSystem*>(data)->encode(context); },
                        .data     = this,
                        .priority = jobs::Priority::Low,
                        .queue    = &m_tasks,
                    }
                );
            case State::Writing:
                format_path(m_target.name);
                return m_async_io.submit(
                    io::WriteFileDesc{.path = m_path, .data = m_file.bytes(), .queue = &m_io_results}
                );
            case State::OpeningFile:
                format_path(m_target.name);
                return m_async_io.submit(io::OpenDesc{.path = m_path, .queue = &m_io_results});
            case State::Reading:
                return m_async_io.submit(
                    io::ReadDesc{.file = m_handle, .destination = m_file.bytes(), .queue = &m_io_results}
                );
            case State::Checking:
                return m_jobs.submit(
                    jobs::TaskDesc{
                        .function = [](jobs::JobContext& context,
                                       void*             data) { static_cast<SaveSystem*>(data)->check(context); },
                        .data     = this,
                        .priority = jobs::Priority::Normal,
                        .queue    = &m_tasks,
                    }
                );
            default:
                return StatusCode::InvalidArgument;
        }
    }

    void SaveSystem::collect_results() noexcept {
        jobs::Completion task;
        if (m_tasks.poll({&task, 1})) {
            finish_task(task.status);
        }

        io::Completion request;
        if (m_io_results.poll({&request, 1})) {
            finish_request(request);
        }
    }

    void SaveSystem::finish_task(Status status) noexcept {
        m_is_submitted = false;
        if (m_state == State::Encoding) {
            if (status) {
                m_state = State::Writing;
            } else {
                finish_save(status);
            }

            return;
        }

        if (m_is_cancelled) {
            return; // The next submission ends the operation.
        }

        if (!status) {
            finish_open(status);
            return;
        }

        m_state     = State::Open;
        m_last_open = StatusCode::Ok;
    }

    void SaveSystem::finish_request(const io::Completion& completion) noexcept {
        m_is_submitted = false;
        if (m_state == State::Writing) {
            finish_save(completion.status);
            return;
        }

        if (m_state == State::OpeningFile) {
            m_handle = completion.file;
        }

        if (m_is_cancelled) {
            return;
        }

        Status status = completion.status;
        if (status && m_state == State::OpeningFile) {
            const u64 size = completion.byte_count;
            m_file.clear();
            if (size < sizeof(detail::FileHeader) || size > detail::MAX_FILE_SIZE) {
                status = StatusCode::CorruptData;
            } else if (!m_file.grow(static_cast<usize>(size))) {
                status = StatusCode::OutOfMemory;
            } else {
                m_state = State::Reading;
                return;
            }
        }

        close_file();
        if (status) {
            m_state = State::Checking;
        } else {
            finish_open(status);
        }
    }

    void SaveSystem::finish_save(Status status) noexcept {
        m_state          = State::Idle;
        m_last_save      = status;
        m_last_save_time = Clock::now();
        if (!status) {
            WG_LOG_ERROR(LOG_SAVE, "cannot save '{}': {}", m_target.name, status);
            return;
        }

        SaveSlot* const slot = find_slot(m_target.name);
        if (slot) {
            *slot = m_target;
        } else {
            m_slots.push_back(m_target);
        }
    }

    void SaveSystem::finish_open(Status status) noexcept {
        WG_LOG_WARNING(LOG_SAVE, "cannot open save '{}': {}", m_target.name, status);
        m_state              = State::Idle;
        m_last_open          = status;
        SaveSlot* const slot = find_slot(m_target.name);
        if (!slot || status == StatusCode::OutOfMemory || status == StatusCode::Cancelled) {
            return;
        }

        slot->status = status;
        if (m_opens_newest) {
            m_open_name.clear();
            m_is_open_waiting = true;
        }
    }

    void SaveSystem::wait_for_encoding() noexcept {
        if (m_state == State::Capturing && m_captured_count.load(std::memory_order_acquire) != m_sections.size()) {
            finish_save(StatusCode::Cancelled);
            return;
        }

        while (m_state == State::Capturing || m_state == State::Encoding) {
            submit_work();
            if (!m_is_submitted) {
                std::this_thread::yield();
            }

            m_tasks.drain([this](const jobs::Completion& completion) { finish_task(completion.status); });
        }
    }

    void SaveSystem::drop_requests() noexcept {
        if (!m_requests.empty()) {
            WG_LOG_WARNING(LOG_SAVE, "{} waiting saves are dropped", m_requests.size());
        }

        m_requests.clear();
        m_is_autosave_waiting = false;
    }

    void SaveSystem::close_file() noexcept {
        if (m_handle) {
            m_files.close(m_handle);
            m_handle = {};
        }
    }

    void SaveSystem::encode(jobs::JobContext& context) noexcept {
        detail::FilePacker packer(m_file, m_workspace);
        Status             status = packer.begin(static_cast<u32>(m_sections.size()));
        for (const Entry& entry : m_sections) {
            if (!status) {
                break;
            }

            m_data.clear();
            SaveWriter writer(m_data);
            status = entry.section->encode(entry.snapshot, writer);
            if (status) {
                status = writer.get_status();
            }

            if (status) {
                status = packer.add_section(entry.name, entry.version, m_data.bytes());
            }

            if (!status) {
                WG_LOG_ERROR(LOG_SAVE, "cannot save section '{}': {}", entry.section->get_name(), status);
            }
        }

        if (!status) {
            context.fail(status);
            return;
        }

        detail::FileHeader header;
        header.number       = m_target.number;
        header.date         = m_target.date;
        header.play_time    = m_target.play_time;
        header.game_version = m_target.game_version;
        write_text(header.game, m_target.game);
        write_text(header.build, m_target.build);
        write_text(header.scene, m_target.scene);
        write_text(header.title, m_target.title);
        packer.finish(header);
    }

    void SaveSystem::check(jobs::JobContext& context) noexcept {
        detail::FileHeader header;
        const Status       status = detail::unpack_file(m_file.bytes(), m_game_version, header, m_data, m_loaded);
        if (status) {
            read_header(header, m_target);
        } else {
            context.fail(status);
        }
    }

    SaveSlot* SaveSystem::find_slot(StringView name) noexcept {
        const auto found = std::ranges::find_if(m_slots, [&](const SaveSlot& slot) { return slot.name == name; });
        return found == m_slots.end() ? nullptr : &*found;
    }

    /** @brief Check whether a slot exists or a new one fits, also after all saves requested before. */
    bool SaveSystem::has_room(StringView slot) noexcept {
        if (find_slot(slot) || is_autosave_name(slot) || (is_saving() && m_target.name == slot)) {
            return true;
        }

        const auto is_manual = [](StringView name) { return !is_autosave_name(name); };
        usize      count     = static_cast<usize>(std::ranges::count_if(m_slots, is_manual, &SaveSlot::name));
        for (const Request& waiting : m_requests) {
            count += is_manual(waiting.slot) && !find_slot(waiting.slot) ? 1 : 0;
        }

        if (is_saving() && is_manual(m_target.name) && !find_slot(m_target.name) && !is_requested(m_target.name)) {
            ++count;
        }

        return count < m_max_slots;
    }

    bool SaveSystem::is_saving() const noexcept {
        return m_state >= State::Capturing && m_state <= State::Writing;
    }

    bool SaveSystem::is_requested(StringView slot) const noexcept {
        return std::ranges::any_of(m_requests, [&](const Request& waiting) { return waiting.slot == slot; });
    }

    const SaveSlot* SaveSystem::find_newest() const noexcept {
        const SaveSlot* newest = nullptr;
        for (const SaveSlot& slot : m_slots) {
            if (slot.status && (!newest || slot.number > newest->number)) {
                newest = &slot;
            }
        }

        return newest;
    }

    void SaveSystem::format_path(StringView slot) noexcept {
        WG_VERIFY(try_format_to(m_path, "{}/{}{}", m_folder, slot, EXTENSION));
    }

    SaveSlot SaveSystem::read_slot(StringView name) noexcept {
        SaveSlot slot;
        slot.name.assign(name);
        format_path(name);
        const Result<io::FileHandle> file = m_files.open(m_path);
        if (!file) {
            slot.status = file.status();
            return slot;
        }

        detail::FileHeader header;
        slot.status = m_files.read(file.value(), 0, std::as_writable_bytes(Span<detail::FileHeader>(&header, 1)));
        m_files.close(file.value());
        if (!slot.status) {
            slot.status = StatusCode::CorruptData; // Too short for a header, or unreadable.
            return slot;
        }

        slot.status = detail::check_header(header, m_game_version);
        if (slot.status || header.format_version == detail::FORMAT_VERSION) {
            read_header(header, slot);
        }

        return slot;
    }

} // namespace wmoge::save
