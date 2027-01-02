// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "page_source_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/query.hpp>
#include <wmoge/ecs/storage.hpp>
#include <wmoge/ecs/world_definition.hpp>

#include <mutex>

namespace wmoge::ecs::detail {

    /** @brief Page of records. Their number runs through all pages of a stream. */
    struct MessagePage {
        static constexpr u32 DATA_OFFSET = 64;

        MessagePage* next  = nullptr;
        u64          first = 0; ///< Number of the first record.
        u32          count = 0;

        [[nodiscard]] byte* data() noexcept { return reinterpret_cast<byte*>(this) + DATA_OFFSET; }
    };

    /**
     * @brief Messages of one type, or removed values of one component.
     * Each reader has its own cursor. A page is released once every reader has passed it.
     */
    class RecordStream {
    public:
        RecordStream(Allocator& allocator, PageSource& pages, const StreamRecord& layout) noexcept
            : m_pages(pages),
              m_readers(allocator),
              m_layout(layout),
              m_page_capacity((CHUNK_SIZE - MessagePage::DATA_OFFSET) / layout.stride) {}

        ~RecordStream();

        RecordStream(const RecordStream&)            = delete;
        RecordStream& operator=(const RecordStream&) = delete;

        [[nodiscard]] const StreamRecord& get_layout() const noexcept { return m_layout; }
        [[nodiscard]] u32 get_page_capacity() const noexcept { return m_page_capacity; }

        /** @brief Copy one record into raw storage of this layout. */
        void write_record(byte* record, Entity target, const void* value) const noexcept;

        /** @brief Add a cursor of an equal or longer lifetime. Pages wait for all cursors. */
        void add_reader(const RecordCursor& cursor) noexcept;

        void append(Entity target, const void* value) noexcept;

        /** @brief Add the same value for every entity of a list. Null entities are skipped. */
        void append(Span<const Entity> targets, const void* value) noexcept;

        /** @brief Copy records with the layout of this stream. */
        void append(const byte* records, u32 count) noexcept;

        /** @brief Let a cursor cover all records that exist now. */
        void open(RecordCursor& cursor) noexcept;

        /** @brief Move a cursor past the records it covers and release the pages that all cursors have passed. */
        void close(RecordCursor& cursor) noexcept;

        /** @brief Return the next record of an open cursor, or null. */
        [[nodiscard]] static const byte* read(RecordCursor& cursor, u32 stride) noexcept;

    private:
        [[nodiscard]] byte* reserve(u32 max_count, u32& out_count) noexcept;

    private:
        PageSource&                m_pages;
        Array<const RecordCursor*> m_readers;
        StreamRecord               m_layout;
        u32                        m_page_capacity;
        std::mutex                 m_mutex;
        MessagePage*               m_first = nullptr;
        MessagePage*               m_last  = nullptr;
        u64                        m_end   = 0; ///< Number of the next record.
    };

} // namespace wmoge::ecs::detail
