// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "record_stream_internal.hpp"

#include "growth_internal.hpp"

#include <wmoge/core/assert.hpp>

#include <algorithm>
#include <cstring>
#include <memory>

namespace wmoge::ecs::detail {

    RecordStream::~RecordStream() {
        while (m_first) {
            MessagePage* page = m_first;
            m_first           = page->next;
            m_pages.release(page);
        }
    }

    void RecordStream::write_record(byte* record, Entity target, const void* value) const noexcept {
        std::memcpy(record, &target, sizeof(target));
        if (m_layout.value_size) {
            std::memcpy(record + m_layout.value_offset, value, m_layout.value_size);
        }
    }

    void RecordStream::add_reader(const RecordCursor& cursor) noexcept {
        push(m_readers, &cursor, WG_ALLOC_META("ecs stream readers"));
    }

    void RecordStream::append(Entity target, const void* value) noexcept {
        const std::lock_guard lock(m_mutex);
        u32                   count = 0;
        write_record(reserve(1, count), target, value);
    }

    void RecordStream::append(Span<const Entity> targets, const void* value) noexcept {
        const std::lock_guard lock(m_mutex);
        for (const Entity target : targets) {
            if (target) {
                u32 count = 0;
                write_record(reserve(1, count), target, value);
            }
        }
    }

    void RecordStream::append(const byte* records, u32 count) noexcept {
        const std::lock_guard lock(m_mutex);
        while (count) {
            u32   written = 0;
            byte* target  = reserve(count, written);
            std::memcpy(target, records, usize{written} * m_layout.stride);
            records += usize{written} * m_layout.stride;
            count -= written;
        }
    }

    void RecordStream::open(RecordCursor& cursor) noexcept {
        const std::lock_guard lock(m_mutex);
        MessagePage*          page = m_first;
        while (page && page->first + page->count <= cursor.position) {
            page = page->next;
        }

        cursor.page = page;
        cursor.end  = m_end;
    }

    void RecordStream::close(RecordCursor& cursor) noexcept {
        const std::lock_guard lock(m_mutex);
        cursor.position = cursor.end;
        cursor.page     = nullptr;

        u64 oldest = m_end;
        for (const RecordCursor* reader : m_readers) {
            oldest = (std::min)(oldest, reader->position);
        }

        while (m_first && m_first->first + m_first->count <= oldest) {
            MessagePage* page = m_first;
            m_first           = page->next;
            m_last            = m_first ? m_last : nullptr;
            m_pages.release(page);
        }
    }

    const byte* RecordStream::read(RecordCursor& cursor, u32 stride) noexcept {
        if (cursor.position >= cursor.end) {
            return nullptr;
        }

        if (cursor.position == cursor.page->first + cursor.page->count) {
            cursor.page = cursor.page->next;
        }

        return cursor.page->data() + (cursor.position++ - cursor.page->first) * stride;
    }

    byte* RecordStream::reserve(u32 max_count, u32& out_count) noexcept {
        if (!m_last || m_last->count == m_page_capacity) {
            auto* page  = std::construct_at(reinterpret_cast<MessagePage*>(m_pages.acquire()));
            page->first = m_end;
            if (m_last) {
                m_last->next = page;
            } else {
                m_first = page;
            }

            m_last = page;
        }

        out_count    = (std::min)(max_count, m_page_capacity - m_last->count);
        byte* record = m_last->data() + usize{m_last->count} * m_layout.stride;
        m_last->count += out_count;
        m_end += out_count;
        return record;
    }

} // namespace wmoge::ecs::detail
