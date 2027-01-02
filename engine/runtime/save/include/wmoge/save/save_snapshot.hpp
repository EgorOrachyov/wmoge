// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>
#include <wmoge/schema/schema.hpp>

#include <atomic>
#include <cstring>
#include <type_traits>

namespace wmoge::save {

    /**
     * @brief Translates references to assets, because only their IDs are permanent.
     * Handles are passed as the bits of a schema::AssetRef.
     */
    class SaveAssets {
    public:
        virtual ~SaveAssets() = default;

        /** @brief Return the ID of an asset in use. Called during the capture, from several threads. */
        [[nodiscard]] virtual Uuid get_id(StringId type, u64 handle) const noexcept = 0;

        /** @brief Return the handle of an asset, or zero if it does not exist. Called on the main thread. */
        [[nodiscard]] virtual u64 get_handle(StringId type, const Uuid& id) noexcept = 0;
    };

    /** @brief Fixed block for copied or loaded data. Allocation is thread-safe and frees nothing before the reset. */
    class SaveMemory {
    public:
        explicit SaveMemory(Span<byte> block = {}) noexcept
            : m_block(block) {}

        SaveMemory(const SaveMemory&)            = delete;
        SaveMemory& operator=(const SaveMemory&) = delete;

        void set_block(Span<byte> block) noexcept {
            m_block = block;
            reset();
        }

        /** @brief Return null without space. From then on, `is_exhausted` is set. */
        [[nodiscard]] WG_ENGINE_API void* allocate(usize size, usize alignment) noexcept;

        void reset() noexcept {
            m_used         = 0;
            m_is_exhausted = false;
        }

        [[nodiscard]] usize get_used_size() const noexcept { return m_used.load(std::memory_order_relaxed); }
        [[nodiscard]] bool is_exhausted() const noexcept { return m_is_exhausted.load(std::memory_order_relaxed); }

    private:
        Span<byte>         m_block;
        std::atomic<usize> m_used{0};
        std::atomic<bool>  m_is_exhausted{false};
    };

    /**
     * @brief Copy of the data of one section, taken during a frame and encoded later.
     *
     * Every copy returns null or an empty span once the memory is exhausted. The save then fails, so a section only
     * has to avoid using the missing memory.
     *
     * @par Thread safety
     * A section can copy from several jobs at once.
     */
    class SaveSnapshot {
    public:
        SaveSnapshot() noexcept = default;

        explicit SaveSnapshot(SaveMemory& memory, const SaveAssets* assets = nullptr) noexcept
            : m_memory(&memory),
              m_assets(assets) {}

        [[nodiscard]] WG_ENGINE_API void* allocate(usize size, usize alignment) noexcept;

        /** @brief Copy plain values. */
        template<typename T>
        [[nodiscard]] Span<const T> copy(Span<const T> values) noexcept {
            static_assert(std::is_trivially_copyable_v<T>);
            void* const target = values.empty() ? nullptr : allocate(values.size_bytes(), alignof(T));
            if (!target) {
                return {};
            }

            std::memcpy(target, values.data(), values.size_bytes());
            return {static_cast<const T*>(target), values.size()};
        }

        template<typename T>
        [[nodiscard]] const T* copy(const T& value) noexcept {
            return copy(Span<const T>(&value, 1)).data();
        }

        /**
         * @brief Copy schema structs for SaveWriter, including their strings, arrays and references.
         * Only fields with the attribute `save` can be used in the copy, and asset references only by the writer.
         */
        template<typename T>
        [[nodiscard]] Span<const T> copy_structs(Span<const T> values) noexcept {
            const schema::SaveTable* const table = schema::type_of<T>().save;
            return {static_cast<const T*>(copy_structs(table, values.data(), values.size())), get_count(values.size())};
        }

        template<typename T>
        [[nodiscard]] const T* copy_struct(const T& value) noexcept {
            return copy_structs(Span<const T>(&value, 1)).data();
        }

        /** @brief Copy an array of structs whose type is known only by its table. */
        [[nodiscard]] WG_ENGINE_API const void*
        copy_structs(const schema::SaveTable* table, const void* values, usize count) noexcept;

        /** @brief Set what `encode` starts from. */
        void set_data(const void* data) noexcept { m_data = data; }

        /** @brief Return what `capture` has set, or null. */
        template<typename T>
        [[nodiscard]] const T* get_data() const noexcept {
            return static_cast<const T*>(m_data);
        }

    private:
        /** @brief Without memory, no elements exist. */
        [[nodiscard]] usize get_count(usize count) const noexcept { return m_memory->is_exhausted() ? 0 : count; }

    private:
        SaveMemory*       m_memory = nullptr;
        const SaveAssets* m_assets = nullptr;
        const void*       m_data   = nullptr;
    };

} // namespace wmoge::save
