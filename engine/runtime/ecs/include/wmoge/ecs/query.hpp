// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/access.hpp>
#include <wmoge/ecs/entity.hpp>
#include <wmoge/ecs/storage.hpp>

#include <array>
#include <atomic>
#include <tuple>
#include <type_traits>
#include <utility>

namespace wmoge::ecs {

    class World;

    namespace detail {

        inline constexpr usize MAX_WORDS = 32;

        struct MessagePage;

        /** @brief Collects the messages of one batch before they are shared. */
        struct MessageWriter {
            byte* page  = nullptr;
            u32   count = 0;
        };

        /** @brief Unread records of one system. */
        struct RecordCursor {
            MessagePage* page     = nullptr;
            u64          position = 0; ///< Number of the next record.
            u64          end      = 0;
        };

        /** @brief Everything a query needs for the share of one batch. */
        struct SystemBatch {
            World*                 world = nullptr;
            const TypeIndex*       types = nullptr; ///< Component, world data or message stream of each word.
            Span<const ChunkRange> ranges;
            Span<const EntitySlot> slots;
            void* const*           world_data = nullptr;
            const RecordCursor*    cursors    = nullptr; ///< One per word.
            MessageWriter*         writers    = nullptr; ///< One per word.
            u32                    version    = 0;
            u32                    last_run   = 0;
        };

        WG_ENGINE_API void
        send_message(const SystemBatch& batch, usize word, Entity target, const void* message) noexcept;

        /** @brief Send the same message to every entity of a list. Null entities are skipped. */
        WG_ENGINE_API void
        send_messages(const SystemBatch& batch, usize word, Span<const Entity> targets, const void* message) noexcept;

        /** @brief Return the next record and advance, or null at the end. */
        [[nodiscard]] WG_ENGINE_API const byte*
        read_record(const SystemBatch& batch, usize word, RecordCursor& cursor) noexcept;

        /** @brief Bytes from the start of a record to its value. */
        [[nodiscard]] constexpr usize get_record_offset(usize alignment) noexcept {
            return alignment > sizeof(Entity) ? alignment : sizeof(Entity);
        }

        /** @brief Argument of one word, prepared for a chunk. */
        template<AccessKind KIND, typename T, bool IS_PLAIN>
        struct Fetch;

        template<typename T>
        struct ReadFetch {
            const T* values = nullptr;

            ReadFetch(const SystemBatch& batch, usize word, const ChunkRange& range) noexcept {
                if (const Column* column = range.chunk->find_column(batch.types[word])) {
                    values = reinterpret_cast<const T*>(range.chunk->data() + column->offset);
                }
            }

            [[nodiscard]] bool marks_rows() const noexcept { return false; }
            void mark(u32) const noexcept {}
        };

        /** @brief Whole chunks count as changed. Tracked components count as changed for each visited entity. */
        template<typename T>
        struct PlainFetch {
            T*   values   = nullptr;
            u32* versions = nullptr;
            u32  version  = 0;

            PlainFetch(const SystemBatch& batch, usize word, const ChunkRange& range) noexcept
                : version(batch.version) {
                if (const Column* column = range.chunk->find_column(batch.types[word])) {
                    values   = reinterpret_cast<T*>(range.chunk->data() + column->offset);
                    versions = range.chunk->entity_versions(*column);
                    range.chunk->version(*column).store(version, std::memory_order_relaxed);
                }
            }

            [[nodiscard]] bool marks_rows() const noexcept { return versions != nullptr; }

            void mark(u32 row) const noexcept {
                if (versions) {
                    versions[row] = version;
                }
            }
        };

        template<typename T>
        struct MutFetch {
            T*                values        = nullptr;
            u32*              versions      = nullptr;
            std::atomic<u32>* chunk_version = nullptr;
            u32               version       = 0;

            MutFetch(const SystemBatch& batch, usize word, const ChunkRange& range) noexcept
                : version(batch.version) {
                if (const Column* column = range.chunk->find_column(batch.types[word])) {
                    values        = reinterpret_cast<T*>(range.chunk->data() + column->offset);
                    versions      = range.chunk->entity_versions(*column);
                    chunk_version = &range.chunk->version(*column);
                }
            }

            [[nodiscard]] bool marks_rows() const noexcept { return false; }
            void mark(u32) const noexcept {}

            [[nodiscard]] Mut<T> get(u32 row, const byte*) const noexcept {
                if (!values) {
                    return {};
                }

                return {values + row, versions ? versions + row : nullptr, chunk_version, version};
            }
        };

        template<typename T, bool IS_PLAIN>
        struct Fetch<AccessKind::Read, T, IS_PLAIN> : ReadFetch<T> {
            using Argument = const T&;
            using ReadFetch<T>::ReadFetch;
            [[nodiscard]] Argument get(u32 row, const byte*) const noexcept { return this->values[row]; }
        };

        template<typename T, bool IS_PLAIN>
        struct Fetch<AccessKind::OptionalRead, T, IS_PLAIN> : ReadFetch<T> {
            using Argument = const T*;
            using ReadFetch<T>::ReadFetch;
            [[nodiscard]] Argument get(u32 row, const byte*) const noexcept {
                return this->values ? this->values + (std::is_empty_v<T> ? 0 : row) : nullptr;
            }
        };

        template<typename T>
        struct Fetch<AccessKind::Write, T, true> : PlainFetch<T> {
            using Argument = T&;
            using PlainFetch<T>::PlainFetch;
            [[nodiscard]] Argument get(u32 row, const byte*) const noexcept { return this->values[row]; }
        };

        template<typename T>
        struct Fetch<AccessKind::OptionalWrite, T, true> : PlainFetch<T> {
            using Argument = T*;
            using PlainFetch<T>::PlainFetch;
            [[nodiscard]] Argument get(u32 row, const byte*) const noexcept {
                return this->values ? this->values + row : nullptr;
            }
        };

        template<typename T>
        struct Fetch<AccessKind::Write, T, false> : MutFetch<T> {
            using Argument = Mut<T>;
            using MutFetch<T>::MutFetch;
        };

        template<typename T>
        struct Fetch<AccessKind::OptionalWrite, T, false> : MutFetch<T> {
            using Argument = Mut<T>;
            using MutFetch<T>::MutFetch;
        };

        template<typename T, bool IS_PLAIN>
        struct Fetch<AccessKind::Receive, T, IS_PLAIN> {
            using Argument = const T&;

            Fetch(const SystemBatch&, usize, const ChunkRange&) noexcept {}

            [[nodiscard]] bool marks_rows() const noexcept { return false; }
            void mark(u32) const noexcept {}

            [[nodiscard]] Argument get(u32, const byte* record) const noexcept {
                return *reinterpret_cast<const T*>(record + get_record_offset(alignof(T)));
            }
        };

    } // namespace detail

    /** @brief Arrays of one chunk with the declared components. Entries of all arrays match by position. */
    template<typename... Words>
    class ChunkView {
        template<typename Word>
        static constexpr bool HAS = (std::is_same_v<Word, Words> || ...);

    public:
        ChunkView(const detail::SystemBatch& batch, const detail::ChunkRange& range) noexcept
            : m_batch(&batch),
              m_range(&range) {}

        [[nodiscard]] usize size() const noexcept { return m_range->end - m_range->begin; }

        [[nodiscard]] Span<const Entity> get_entities() const noexcept {
            return {m_range->chunk->entities() + m_range->begin, size()};
        }

        /** @brief Values of a component, or nothing if an optional one is missing. */
        template<typename T>
            requires(HAS<Read<T>> || HAS<Write<T>> || HAS<Optional<Read<T>>> || HAS<Optional<Write<T>>>)
        [[nodiscard]] Span<const T> read() const noexcept {
            const detail::Column* column = find_column<T>();
            return column ? Span<const T>{get_values<T>(*column), size()} : Span<const T>{};
        }

        /** @brief Mutable values. All of them count as changed. */
        template<typename T>
            requires(HAS<Write<T>> || HAS<Optional<Write<T>>>)
        [[nodiscard]] Span<T> write() const noexcept {
            const detail::Column* column = find_column<T>();
            if (!column) {
                return {};
            }

            detail::Chunk& chunk = *m_range->chunk;
            chunk.version(*column).store(m_batch->version, std::memory_order_relaxed);
            if (u32* versions = chunk.entity_versions(*column)) {
                for (u32 row = m_range->begin; row < m_range->end; ++row) {
                    versions[row] = m_batch->version;
                }
            }

            return {get_values<T>(*column), size()};
        }

    private:
        template<typename T>
        [[nodiscard]] const detail::Column* find_column() const noexcept {
            constexpr detail::Access ACCESSES[] = {detail::WordTraits<Words>::ACCESS...};
            for (usize i = 0; i < sizeof...(Words); ++i) {
                if (detail::is_component_word(ACCESSES[i].kind) && ACCESSES[i].type.id == TYPE_KEY<T>.id) {
                    return m_range->chunk->find_column(m_batch->types[i]);
                }
            }

            return nullptr;
        }

        template<typename T>
        [[nodiscard]] T* get_values(const detail::Column& column) const noexcept {
            return reinterpret_cast<T*>(m_range->chunk->data() + column.offset) + m_range->begin;
        }

    private:
        const detail::SystemBatch* m_batch;
        const detail::ChunkRange*  m_range;
    };

    /**
     * @brief The declared data of a system, limited to the share of its job.
     * Access without a matching word does not compile.
     */
    template<typename... Words>
    class Query {
        static_assert(sizeof...(Words) <= detail::MAX_WORDS, "Too many access words");

        static constexpr std::array<detail::Access, sizeof...(Words)> LIST{detail::WordTraits<Words>::ACCESS...};

        [[nodiscard]] static consteval usize count(detail::AccessKind kind) noexcept {
            usize result = 0;
            for (const detail::Access& access : LIST) {
                result += access.kind == kind;
            }

            return result;
        }

        [[nodiscard]] static consteval usize count_words(bool (*predicate)(detail::AccessKind) noexcept) noexcept {
            usize result = 0;
            for (const detail::Access& access : LIST) {
                result += predicate(access.kind);
            }

            return result;
        }

        static constexpr bool HAS_RECEIVE    = count(detail::AccessKind::Receive) != 0;
        static constexpr bool HAS_CHANGED    = count(detail::AccessKind::Changed) != 0;
        static constexpr bool HAS_COMPONENTS = count_words(&detail::is_component_word) != 0;

        static_assert(count(detail::AccessKind::Receive) <= 1, "A system receives one type of message");

        template<typename Word>
        static constexpr bool HAS = (std::is_same_v<Word, Words> || ...);

        /** @brief Position of the first word that is one of the candidates. */
        template<typename... Candidates>
        [[nodiscard]] static consteval usize find_word() noexcept {
            const bool matches[] = {is_one_of<Words, Candidates...>()...};
            usize      index     = 0;
            while (!matches[index]) {
                ++index;
            }

            return index;
        }

        template<typename Word, typename... Candidates>
        [[nodiscard]] static consteval bool is_one_of() noexcept {
            return (std::is_same_v<Word, Candidates> || ...);
        }

    public:
        static constexpr Span<const detail::Access> ACCESSES{LIST};

        explicit Query(const detail::SystemBatch& batch) noexcept
            : m_batch(&batch) {}

        /**
         * @brief Call a function with the declared components of each entity, or once per received message.
         *
         * Arguments follow the order of the words. An Entity may come first. Take components that track single entities
         * as Mut<T>, because a plain reference marks every visited entity as changed.
         */
        template<typename Function>
        void each(Function&& function) const {
            static_assert(HAS_COMPONENTS || HAS_RECEIVE, "The query selects no entities");
            constexpr Call CALL = select_call<Function>();
            static_assert(CALL.is_valid, "The parameters of the function do not match the access words");
            if constexpr (CALL.is_valid) {
                for (const detail::ChunkRange& range : m_batch->ranges) {
                    visit<CALL>(range, function, make_arguments());
                }
            }
        }

        class ChunkIterator {
        public:
            ChunkIterator(const detail::SystemBatch& batch, const detail::ChunkRange* range) noexcept
                : m_batch(&batch),
                  m_range(range) {}

            [[nodiscard]] ChunkView<Words...> operator*() const noexcept { return {*m_batch, *m_range}; }
            [[nodiscard]] bool operator==(const ChunkIterator& other) const noexcept = default;

            ChunkIterator& operator++() noexcept {
                ++m_range;
                return *this;
            }

        private:
            const detail::SystemBatch* m_batch;
            const detail::ChunkRange*  m_range;
        };

        struct ChunkList {
            const detail::SystemBatch* batch;

            [[nodiscard]] ChunkIterator begin() const noexcept { return {*batch, batch->ranges.data()}; }
            [[nodiscard]] ChunkIterator end() const noexcept {
                return {*batch, batch->ranges.data() + batch->ranges.size()};
            }
        };

        /** @brief Chunks as plain arrays. `Changed` selects whole chunks here. */
        [[nodiscard]] ChunkList chunks() const noexcept
            requires(HAS_COMPONENTS && !HAS_RECEIVE)
        {
            return {m_batch};
        }

        /** @brief Component of any entity, or null if either is missing. */
        template<typename T>
            requires(HAS<ReadAny<T>> || HAS<WriteAny<T>>)
        [[nodiscard]] const T* find(Entity entity) const noexcept {
            const Place place = find_place(entity, find_word<ReadAny<T>, WriteAny<T>>());
            return place.column ? get_value<T>(place) : nullptr;
        }

        /** @brief Mutable component of any entity, or null. It counts as changed. */
        template<typename T>
            requires(HAS<WriteAny<T>>)
        [[nodiscard]] T* edit(Entity entity) const noexcept {
            const Place place = find_place(entity, find_word<WriteAny<T>>());
            if (!place.column) {
                return nullptr;
            }

            place.chunk->version(*place.column).store(m_batch->version, std::memory_order_relaxed);
            if (u32* versions = place.chunk->entity_versions(*place.column)) {
                versions[place.row] = m_batch->version;
            }

            return get_value<T>(place);
        }

        template<typename T>
            requires(HAS<ReadWorld<T>> || HAS<WriteWorld<T>>)
        [[nodiscard]] const T& read_data() const noexcept {
            return *static_cast<const T*>(
                m_batch->world_data[m_batch->types[find_word<ReadWorld<T>, WriteWorld<T>>()]]
            );
        }

        template<typename T>
            requires(HAS<WriteWorld<T>>)
        [[nodiscard]] T& write_data() const noexcept {
            return *static_cast<T*>(m_batch->world_data[m_batch->types[find_word<WriteWorld<T>>()]]);
        }

        /** @brief Send a message. Nothing happens if the target is gone when it is processed. */
        template<typename M>
            requires(HAS<Send<M>>)
        void send(Entity target, const M& message) const noexcept {
            if (target) {
                detail::send_message(*m_batch, find_word<Send<M>>(), target, &message);
            }
        }

        template<typename M>
            requires(HAS<Send<M>>)
        void send(Span<const Entity> targets, const M& message) const noexcept {
            detail::send_messages(*m_batch, find_word<Send<M>>(), targets, &message);
        }

        /** @brief Send a message without a target. Only receivers without component words get it. */
        template<typename M>
            requires(HAS<Send<M>>)
        void send_to_world(const M& message) const noexcept {
            detail::send_message(*m_batch, find_word<Send<M>>(), {}, &message);
        }

        /** @brief Call `function(Entity, const T&)` for every component removed since the system last ran. */
        template<typename T, typename Function>
            requires(HAS<Removed<T>>)
        void each_removed(Function&& function) const {
            constexpr usize      WORD   = find_word<Removed<T>>();
            detail::RecordCursor cursor = m_batch->cursors[WORD];
            while (const byte* record = detail::read_record(*m_batch, WORD, cursor)) {
                function(
                    *reinterpret_cast<const Entity*>(record),
                    *reinterpret_cast<const T*>(record + detail::get_record_offset(alignof(T)))
                );
            }
        }

    private:
        /** @brief How a function takes the mutable components. */
        struct Call {
            bool is_valid    = false;
            bool has_entity  = false;
            u32  plain_words = 0; ///< One bit per word that is passed as a plain reference.
        };

        struct Place {
            detail::Chunk*        chunk  = nullptr;
            const detail::Column* column = nullptr;
            u32                   row    = 0;
        };

        static constexpr usize ARGUMENT_COUNT = count_words(&detail::is_argument);

        /** @brief Words that are passed to the function, by position. */
        static constexpr std::array<usize, ARGUMENT_COUNT> ARGUMENTS = [] {
            std::array<usize, ARGUMENT_COUNT> result{};
            usize                             next = 0;
            for (usize i = 0; i < LIST.size(); ++i) {
                if (detail::is_argument(LIST[i].kind)) {
                    result[next++] = i;
                }
            }

            return result;
        }();

        static constexpr u32 MUTABLE_WORDS = [] {
            u32 result = 0;
            for (usize i = 0; i < LIST.size(); ++i) {
                result |= detail::is_mutable_argument(LIST[i].kind) ? u32{1} << i : 0;
            }

            return result;
        }();

        [[nodiscard]] static constexpr auto make_arguments() noexcept {
            return []<usize... I>(std::index_sequence<I...>) {
                return std::integer_sequence<usize, ARGUMENTS[I]...>{};
            }(std::make_index_sequence<ARGUMENT_COUNT>{});
        }

        template<usize WORD, u32 PLAIN_WORDS>
        using FetchOf = detail::Fetch<
            LIST[WORD].kind,
            typename detail::WordTraits<std::tuple_element_t<WORD, std::tuple<Words...>>>::Type,
            ((PLAIN_WORDS >> WORD) & 1) != 0>;

        template<typename Function, u32 PLAIN_WORDS, usize... WORDS>
        [[nodiscard]] static consteval Call test_call(std::integer_sequence<usize, WORDS...>) noexcept {
            if constexpr (std::is_invocable_v<Function&, typename FetchOf<WORDS, PLAIN_WORDS>::Argument...>) {
                return {true, false, PLAIN_WORDS};
            } else if constexpr (std::is_invocable_v<
                                     Function&,
                                     Entity,
                                     typename FetchOf<WORDS, PLAIN_WORDS>::Argument...>) {
                return {true, true, PLAIN_WORDS};
            } else {
                return {};
            }
        }

        /** @brief Prefer plain references and try every combination with Mut<T>. */
        template<typename Function, u32 PLAIN_WORDS = MUTABLE_WORDS>
        [[nodiscard]] static consteval Call select_call() noexcept {
            constexpr Call CALL = test_call<Function, PLAIN_WORDS>(make_arguments());
            if constexpr (CALL.is_valid || PLAIN_WORDS == 0) {
                return CALL;
            } else {
                return select_call<Function, (PLAIN_WORDS - 1) & MUTABLE_WORDS>();
            }
        }

        template<Call CALL, typename Function, usize... WORDS>
        void visit(const detail::ChunkRange& range, Function& function, std::integer_sequence<usize, WORDS...>) const {
            if constexpr (!HAS_COMPONENTS) {
                for (u32 i = 0; i < range.message_count; ++i) {
                    const byte* record = range.messages[i].record;
                    call<CALL>(
                        function,
                        *reinterpret_cast<const Entity*>(record),
                        0,
                        record,
                        FetchOf<WORDS, 0>(*m_batch, WORDS, range)...
                    );
                }
            } else {
                visit_rows<CALL>(range, function, FetchOf<WORDS, CALL.plain_words>(*m_batch, WORDS, range)...);
            }
        }

        template<Call CALL, typename Function, typename... Fetches>
        void visit_rows(const detail::ChunkRange& range, Function& function, const Fetches&... fetches) const {
            const Entity*                       entities    = range.chunk->entities();
            [[maybe_unused]] const ChangeFilter filter      = get_filter(range);
            [[maybe_unused]] bool               checks_rows = HAS_CHANGED;
            checks_rows                                     = (checks_rows || ... || fetches.marks_rows());
            if constexpr (HAS_RECEIVE) {
                for (u32 i = 0; i < range.message_count; ++i) {
                    const u32 row = range.messages[i].row;
                    if (filter.accepts(row)) {
                        (fetches.mark(row), ...);
                        call<CALL>(function, entities[row], row, range.messages[i].record, fetches...);
                    }
                }
            } else if (checks_rows) {
                for (u32 row = range.begin; row < range.end; ++row) {
                    if (filter.accepts(row)) {
                        (fetches.mark(row), ...);
                        call<CALL>(function, entities[row], row, nullptr, fetches...);
                    }
                }
            } else {
                for (u32 row = range.begin; row < range.end; ++row) {
                    call<CALL>(function, entities[row], row, nullptr, fetches...);
                }
            }
        }

        template<Call CALL, typename Function, typename... Fetches>
        static void call(Function& function, Entity entity, u32 row, const byte* record, const Fetches&... fetches) {
            if constexpr (CALL.has_entity) {
                function(entity, fetches.get(row, record)...);
            } else {
                function(fetches.get(row, record)...);
            }
        }

        /** @brief Entity versions of the changed words. Chunks without a change were left out before. */
        struct ChangeFilter {
            std::array<const u32*, count(detail::AccessKind::Changed)> versions{};
            u32                                                        last_run = 0;

            /** @brief Columns without entity versions accept every row. */
            [[nodiscard]] bool accepts([[maybe_unused]] u32 row) const noexcept {
                for (const u32* column : versions) {
                    if (column && !detail::is_newer(column[row], last_run)) {
                        return false;
                    }
                }

                return true;
            }
        };

        [[nodiscard]] ChangeFilter get_filter([[maybe_unused]] const detail::ChunkRange& range) const noexcept {
            ChangeFilter filter{.last_run = m_batch->last_run};
            if constexpr (HAS_CHANGED) {
                usize next = 0;
                for (usize i = 0; i < LIST.size(); ++i) {
                    if (LIST[i].kind == detail::AccessKind::Changed) {
                        const detail::Column* column = range.chunk->find_column(m_batch->types[i]);
                        filter.versions[next++]      = range.chunk->entity_versions(*column);
                    }
                }
            }

            return filter;
        }

        [[nodiscard]] Place find_place(Entity entity, usize word) const noexcept {
            if (entity.get_index() >= m_batch->slots.size()) {
                return {};
            }

            const detail::EntitySlot& slot = m_batch->slots[entity.get_index()];
            if (!slot.chunk || slot.generation != entity.get_generation()) {
                return {};
            }

            return {slot.chunk, slot.chunk->find_column(m_batch->types[word]), slot.row};
        }

        template<typename T>
        [[nodiscard]] static T* get_value(const Place& place) noexcept {
            return reinterpret_cast<T*>(place.chunk->data() + place.column->offset)
                   + (std::is_empty_v<T> ? 0 : place.row);
        }

    private:
        const detail::SystemBatch* m_batch;
    };

} // namespace wmoge::ecs
