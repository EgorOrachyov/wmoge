// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "log_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/runtime/runtime_files.generated.hpp>
#include <wmoge/runtime/runtime_files.hpp>
#include <wmoge/serialization/cooked_file.hpp>

#include <memory>

namespace wmoge::runtime {

    namespace {

        static_assert(static_cast<u8>(JobPriority::High) == static_cast<u8>(jobs::Priority::High));
        static_assert(static_cast<u8>(JobPriority::Low) == static_cast<u8>(jobs::Priority::Low));
        static_assert(static_cast<u8>(SystemParallel::Single) == static_cast<u8>(ecs::Parallel::Single));
        static_assert(static_cast<u8>(SystemParallel::Entities) == static_cast<u8>(ecs::Parallel::Entities));

        [[nodiscard]] StringView to_view(const schema::CookedString& text) noexcept {
            const Span<const char> characters = text.view();
            return {characters.data(), characters.size()};
        }

        template<typename To, typename From>
        [[nodiscard]] wmoge::Optional<To> to_optional(const schema::Optional<From>& value) noexcept {
            return value.present ? wmoge::Optional<To>(static_cast<To>(value.value)) : wmoge::Optional<To>();
        }

        template<typename T>
        [[nodiscard]] const T* find(Span<const T> items, StringView name, schema::CookedString T::* member) noexcept {
            for (const T& item : items) {
                if (to_view(item.*member) == name) {
                    return &item;
                }
            }

            return nullptr;
        }

    } // namespace

    struct CookedRuntimeLoader::State {
        explicit State(Allocator& memory) noexcept
            : allocator(memory),
              dependencies(memory),
              jobs(memory),
              entries(memory),
              worlds(memory) {}

        ~State() { allocator.deallocate(file); }

        Allocator&                      allocator;
        void*                           file = nullptr;
        Array<StringView>               dependencies;
        Array<jobs::JobNodeDesc>        jobs;
        Array<ecs::SystemEntry>         entries;
        Array<ecs::WorldDefinitionDesc> worlds;
    };

    CookedRuntimeLoader::CookedRuntimeLoader() noexcept = default;

    CookedRuntimeLoader::~CookedRuntimeLoader() {
        release();
    }

    Result<RuntimeFiles>
    CookedRuntimeLoader::load(io::FileSystem& files, Allocator& allocator, const RuntimeFileNames& names) {
        release();
        m_state = std::construct_at(
            static_cast<State*>(allocator.allocate(sizeof(State), alignof(State), WG_ALLOC_META("runtime files"))),
            allocator
        );
        RuntimeFiles result;
        const Status status = read(files, names, result);
        if (!status) {
            WG_LOG_ERROR(LOG_RUNTIME, "Cannot read '{}': {}", PATH, status);
            release();
            return status;
        }

        return result;
    }

    void CookedRuntimeLoader::release() {
        if (m_state) {
            Allocator& allocator = m_state->allocator;
            std::destroy_at(m_state);
            allocator.deallocate(m_state);
            m_state = nullptr;
        }
    }

    Status CookedRuntimeLoader::read(io::FileSystem& files, const RuntimeFileNames& names, RuntimeFiles& out_files) {
        const Result<io::FileHandle> file = files.open(PATH);
        WG_TRY(file.status());
        const auto size   = static_cast<usize>(files.get_size(file.value()));
        Status     status = StatusCode::CorruptData;
        if (size) {
            constexpr usize ALIGNMENT = serialization::COOKED_FILE_ALIGNMENT;
            m_state->file = m_state->allocator.try_allocate(size, ALIGNMENT, WG_ALLOC_META("runtime files"));
            status        = StatusCode::OutOfMemory;
            if (m_state->file) {
                status = files.read(file.value(), 0, Span<byte>(static_cast<byte*>(m_state->file), size));
            }
        }

        files.close(file.value());
        WG_TRY(status);
        const Result<Span<byte>> block =
            serialization::open_cooked_file(Span<byte>(static_cast<byte*>(m_state->file), size));
        WG_TRY(block.status());
        const Result<const RuntimeData*> data = schema::open_block<RuntimeData>(block.value());
        WG_TRY(data.status());

        // The arrays must not grow later, because descriptions refer to them.
        const FrameData* const frame            = find(data.value()->frames.view(), names.frame, &FrameData::path);
        usize                  dependency_count = 0;
        usize                  entry_count      = 0;
        if (frame) {
            for (const FrameJob& job : frame->file.jobs.view()) {
                dependency_count += job.after.view().size();
            }
        }

        for (const StringView name : names.worlds) {
            if (const WorldFile* const world = find(data.value()->worlds.view(), name, &WorldFile::world)) {
                entry_count += world->logic.view().size() + world->tick.view().size() + world->frame.view().size();
            }
        }

        const AllocationMeta meta = WG_ALLOC_META("runtime files");
        WG_TRY(m_state->dependencies.try_reserve(dependency_count, meta));
        WG_TRY(m_state->jobs.try_reserve(frame ? frame->file.jobs.view().size() : 0, meta));
        WG_TRY(m_state->entries.try_reserve(entry_count, meta));
        WG_TRY(m_state->worlds.try_reserve(names.worlds.size(), meta));

        if (frame) {
            for (const FrameJob& job : frame->file.jobs.view()) {
                const usize first = m_state->dependencies.size();
                for (const schema::CookedString& name : job.after.view()) {
                    m_state->dependencies.push_back(to_view(name));
                }

                m_state->jobs.push_back({
                    .name     = to_view(job.name),
                    .after    = m_state->dependencies.as_span().subspan(first),
                    .grain    = to_optional<u32>(job.grain),
                    .priority = to_optional<jobs::Priority>(job.priority),
                });
            }

            out_files.frame = {.name = to_view(frame->file.graph), .nodes = m_state->jobs.as_span()};
        } else {
            WG_LOG_ERROR(LOG_RUNTIME, "The cooked project has no frame file '{}'", names.frame);
            out_files.has_errors = true;
        }

        const auto add_list = [&](const schema::CookedArray<ListEntry>& list) {
            const usize first = m_state->entries.size();
            for (const ListEntry& entry : list.view()) {
                m_state->entries.push_back({
                    .name     = to_view(entry.name),
                    .parallel = to_optional<ecs::Parallel>(entry.parallel),
                    .grain    = to_optional<u32>(entry.grain),
                });
            }

            return Span<const ecs::SystemEntry>(m_state->entries.as_span().subspan(first));
        };
        for (const StringView name : names.worlds) {
            const WorldFile* const world = find(data.value()->worlds.view(), name, &WorldFile::world);
            if (!world) {
                WG_LOG_ERROR(LOG_RUNTIME, "The cooked project has no kind of world '{}'", name);
                out_files.has_errors = true;
                continue;
            }

            m_state->worlds.push_back({
                .name  = to_view(world->world),
                .logic = add_list(world->logic),
                .tick  = add_list(world->tick),
                .frame = add_list(world->frame),
            });
        }

        out_files.worlds = m_state->worlds.as_span();
        return StatusCode::Ok;
    }

} // namespace wmoge::runtime
