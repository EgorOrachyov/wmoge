// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/completion.hpp>
#include <wmoge/jobs/job_context.hpp>
#include <wmoge/jobs/task.hpp>
#include <wmoge/save/save_buffer.hpp>
#include <wmoge/save/save_section.hpp>
#include <wmoge/save/save_services.hpp>
#include <wmoge/save/save_snapshot.hpp>

#include <atomic>
#include <chrono>
#include <utility>

namespace wmoge {

    namespace config {
        class Settings;
    } // namespace config

    namespace io {
        class AsyncIo;
        class FileSystem;
    } // namespace io

    namespace jobs {
        class JobRegistry;
        class JobSystem;
    } // namespace jobs

} // namespace wmoge

namespace wmoge::save {

    namespace detail {
        struct FileHeader;
        struct LoadedSection;
    } // namespace detail

    inline constexpr usize MAX_SLOT_NAME = 32;

    using SlotName = FixedString<MAX_SLOT_NAME>;

    /** @brief Startup parameters. All texts are copied. */
    struct SaveSystemDesc {
        StringView  game;             ///< Name of the game, at most 64 bytes.
        StringView  build;            ///< Any text that identifies the build, at most 64 bytes.
        u32         game_version = 1; ///< Grows with every release. Saves of a higher version are rejected.
        StringView  folder       = "user:/saves";
        SaveAssets* assets       = nullptr;           ///< Without it, asset references are saved as null.
        usize       capture_size = 8 * 1'024 * 1'024; ///< Bytes for copied or loaded data, reserved at startup.
        u32         max_sections = 64;
        u32         max_slots    = 128; ///< Files in the folder besides autosaves. Further ones are ignored.
    };

    /** @brief Header of a save file, for menus. */
    struct SaveSlot {
        SlotName         name;             ///< File name without the extension.
        Status           status;           ///< CorruptData for a damaged header and VersionMismatch for a newer game.
        u64              number       = 0; ///< Grows with every save.
        i64              date         = 0; ///< Seconds since 1970-01-01 UTC.
        f64              play_time    = 0; ///< Seconds.
        u32              game_version = 0;
        FixedString<64>  game;
        FixedString<64>  build;
        FixedString<128> scene;
        FixedString<128> title;
    };

    struct SaveRequest {
        StringView title; ///< At most 128 bytes.
    };

    enum class SaveState : u8 {
        Idle,
        Saving,  ///< A save is waiting or running.
        Opening, ///< A file is being read and checked.
        Open,    ///< `load` can be called.
    };

    struct SaveStatus {
        SaveState state = SaveState::Idle;
        Status    last_save; ///< Result of the last finished save.
        Status    last_open; ///< Result of the last finished `open`.
    };

    class SaveSystem;

    /** @brief Prevents saving while it exists. Destroy it before SaveSystem. */
    class [[nodiscard]] SaveBlock {
    public:
        SaveBlock() noexcept = default;
        SaveBlock(SaveBlock&& other) noexcept
            : m_count(std::exchange(other.m_count, nullptr)) {}
        SaveBlock& operator=(SaveBlock&& other) noexcept {
            std::swap(m_count, other.m_count);
            return *this;
        }
        ~SaveBlock() { release(); }

        void release() noexcept {
            if (u32* const count = std::exchange(m_count, nullptr)) {
                --*count;
            }
        }

    private:
        friend class SaveSystem;

        explicit SaveBlock(u32& count) noexcept
            : m_count(&count) {
            ++count;
        }

        u32* m_count = nullptr;
    };

    /**
     * @brief Writes and reads save games in the background.
     *
     * The frame file of a program contains two jobs after the simulation: `update_saves`, followed by `capture_save`.
     * Only one save or `open` runs at a time.
     *
     * @par Thread safety
     * Use from the main thread. Neither the simulation nor other users of saved data may run during `capture_save`.
     */
    class SaveSystem {
    public:
        WG_ENGINE_API SaveSystem(
            Allocator&              allocator,
            io::FileSystem&         files,
            io::AsyncIo&            async_io,
            jobs::JobSystem&        jobs,
            jobs::JobRegistry&      frame_jobs,
            const config::Settings& settings
        ) noexcept;
        WG_ENGINE_API ~SaveSystem();

        SaveSystem(const SaveSystem&)            = delete;
        SaveSystem& operator=(const SaveSystem&) = delete;

        /** @brief Reserve memory, register the frame jobs and read the headers of all files. */
        WG_ENGINE_API Status initialize(const SaveSystemDesc& desc) noexcept;

        /** @brief Wait for a captured save to be written. Waiting requests are dropped. */
        WG_ENGINE_API void shutdown() noexcept;

        /** @brief Add a section during initialization. Return InvalidArgument if its name is used. */
        WG_ENGINE_API Status add_section(SaveSection& section) noexcept;

        /** @brief Remove a section before it is destroyed. Waits until a running save no longer needs it. */
        WG_ENGINE_API void remove_section(SaveSection& section) noexcept;

        /** @brief Save to the next file of the rotation as soon as nothing prevents it. */
        WG_ENGINE_API void request_autosave() noexcept;

        /**
         * @brief Save to a slot after the simulation of this frame, or after the running save.
         *
         * Return AccessDenied while a SaveBlock exists or a file is opened, OutOfCapacity without room for another
         * slot and InvalidArgument for a name with other characters than `a-z`, `0-9`, `_` and `-`.
         */
        WG_ENGINE_API Status request_save(StringView slot, const SaveRequest& request = {}) noexcept;

        [[nodiscard]] SaveBlock block() noexcept { return SaveBlock(m_block_count); }

        /** @brief Let autosaves wait for a later frame. Call it in every frame with other expensive work. */
        void defer_autosave() noexcept { m_is_deferred = true; }

        /** @brief Set what the headers of the next saves contain. The scene has at most 128 bytes. */
        WG_ENGINE_API void set_progress(StringView scene, f64 play_time) noexcept;

        /**
         * @brief Read and check a file in the background, after saves requested before. Autosaves wait until `load`,
         * `close` or a failure. Return NotFound if the slot neither exists nor is being saved.
         */
        WG_ENGINE_API Status open(StringView slot) noexcept;

        /** @brief Open the newest valid file. Damaged ones are skipped. Return NotFound if there is none. */
        WG_ENGINE_API Status open_newest() noexcept;

        /** @brief Return the header of the open file, or null. */
        [[nodiscard]] const SaveSlot* get_open_slot() const noexcept {
            return m_state == State::Open ? &m_target : nullptr;
        }

        /** @brief Discard the open file or cancel `open`. */
        WG_ENGINE_API void close() noexcept;

        /** @brief Replace the data of all sections by the open file and close it. Waiting saves are dropped. */
        WG_ENGINE_API Status load() noexcept;

        /** @brief Return all sections to their initial state for a new game. Waiting saves are dropped. */
        WG_ENGINE_API void reset() noexcept;

        /** @brief Return the known files in no particular order. Valid until the next update. */
        [[nodiscard]] Span<const SaveSlot> get_slots() const noexcept { return m_slots.as_span(); }

        /** @brief Read all headers again, after another program changed the folder. Blocks. */
        WG_ENGINE_API Status refresh_slots() noexcept;

        [[nodiscard]] WG_ENGINE_API SaveStatus get_status() const noexcept;

        /** @brief Collect results and start waiting work. Job `update_saves`. */
        WG_ENGINE_API void update() noexcept;

        /** @brief Return the number of sections to capture now. Zero in most frames. */
        [[nodiscard]] WG_ENGINE_API u32 get_capture_count() const noexcept;

        /** @brief Capture one section. Different ones may run in parallel. Job `capture_save`. */
        WG_ENGINE_API void capture(u32 section) noexcept;

    private:
        using Clock = std::chrono::steady_clock;

        enum class State : u8 {
            Idle,
            Capturing, ///< Until all sections are captured.
            Encoding,
            Writing,
            OpeningFile,
            Reading,
            Checking,
            Open,
        };

        struct Entry {
            SaveSection* section;
            StringId     name;
            u32          version;
            SaveSnapshot snapshot;
        };

        struct Request {
            SlotName         slot;
            FixedString<128> title;
        };

        static constexpr usize MAX_REQUESTS = 8;

        void start_waiting_work() noexcept;
        void start_save(StringView slot, StringView title) noexcept;
        [[nodiscard]] SlotName choose_autosave_slot() const noexcept;
        [[nodiscard]] bool is_autosave_due() const noexcept;
        void submit_work() noexcept;
        [[nodiscard]] Status submit_step() noexcept;
        void collect_results() noexcept;
        void finish_task(Status status) noexcept;
        void finish_request(const io::Completion& completion) noexcept;
        void finish_save(Status status) noexcept;
        void finish_open(Status status) noexcept;
        void wait_for_encoding() noexcept;
        void drop_requests() noexcept;
        void close_file() noexcept;
        void encode(jobs::JobContext& context) noexcept;
        void check(jobs::JobContext& context) noexcept;
        [[nodiscard]] SaveSlot* find_slot(StringView name) noexcept;
        [[nodiscard]] bool has_room(StringView slot) noexcept;
        [[nodiscard]] bool is_saving() const noexcept;
        [[nodiscard]] bool is_requested(StringView slot) const noexcept;
        [[nodiscard]] const SaveSlot* find_newest() const noexcept;
        void format_path(StringView slot) noexcept;
        [[nodiscard]] SaveSlot read_slot(StringView name) noexcept;

    private:
        Allocator&              m_allocator;
        io::FileSystem&         m_files;
        io::AsyncIo&            m_async_io;
        jobs::JobSystem&        m_jobs;
        jobs::JobRegistry&      m_frame_jobs;
        const config::Settings& m_settings;

        FixedString<64>              m_game;
        FixedString<64>              m_build;
        FixedString<64>              m_folder;
        u32                          m_game_version = 0;
        u32                          m_max_slots    = 0;
        SaveAssets*                  m_assets       = nullptr;
        Array<Entry>                 m_sections;
        Array<SaveSlot>              m_slots;
        Array<Request>               m_requests; ///< Waiting manual saves.
        Array<detail::LoadedSection> m_loaded;   ///< Sections of the open file.
        jobs::CompletionQueue        m_tasks;
        io::CompletionQueue          m_io_results;

        Span<byte> m_block;     ///< Memory for copied or loaded data.
        SaveMemory m_memory;    ///< Uses the block.
        SaveBuffer m_file;      ///< Contents of the file that is written or read.
        SaveBuffer m_data;      ///< Encoded section or all sections of the open file.
        SaveBuffer m_workspace; ///< For the compressor.

        FixedString<128>  m_path;
        SaveSlot          m_target;    ///< File that is written, read or open.
        SlotName          m_open_name; ///< Next file to open. Empty for the newest.
        io::FileHandle    m_handle;    ///< File that is read.
        FixedString<128>  m_scene;
        f64               m_play_time = 0.0;
        Status            m_last_save;
        Status            m_last_open;
        Clock::time_point m_last_save_time;
        std::atomic<u32>  m_captured_count{0};
        u32               m_block_count         = 0; ///< Existing SaveBlock objects.
        State             m_state               = State::Idle;
        bool              m_is_submitted        = false; ///< The current step waits for its completion.
        bool              m_is_cancelled        = false; ///< Forget the file as soon as the current step ends.
        bool              m_is_open_waiting     = false; ///< Open a file after the running save.
        bool              m_opens_newest        = false; ///< Try the next newest file after a failure.
        bool              m_is_autosave_waiting = false;
        bool              m_is_deferred         = false; ///< No autosave in this frame.
        bool              m_is_game_running     = false; ///< The timer starts with the first load or reset.
    };

} // namespace wmoge::save
