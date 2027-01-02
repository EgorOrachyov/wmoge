// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array_range.hpp>

namespace wmoge {

    /** @brief Inline storage. Only the live prefix is constructed, copied or moved. */
    template<typename T, usize N>
    class FixedArray : public detail::ArrayRange<T> {
        static_assert(N > 0);

    public:
        FixedArray() noexcept {
            this->m_data     = detail::start_storage<T>(m_storage, sizeof(m_storage));
            this->m_capacity = N;
        }

        ~FixedArray() { this->clear(); }

        FixedArray(const FixedArray& other)
            requires std::is_copy_constructible_v<T>
            : FixedArray() {
            this->append(other.as_span());
        }

        FixedArray(FixedArray&& other) noexcept(std::is_nothrow_move_constructible_v<T>)
            requires std::is_move_constructible_v<T>
            : FixedArray() {
            *this = std::move(other);
        }

        FixedArray& operator=(const FixedArray& other)
            requires std::is_copy_constructible_v<T>
        {
            if (this != &other) {
                this->clear();
                this->append(other.as_span());
            }

            return *this;
        }

        FixedArray& operator=(FixedArray&& other) noexcept(std::is_nothrow_move_constructible_v<T>)
            requires std::is_move_constructible_v<T>
        {
            if (this != &other) {
                this->clear();
                for (auto& v : other) {
                    this->emplace_back(std::move(v));
                }

                other.clear();
            }

            return *this;
        }

    private:
        alignas(T) byte m_storage[sizeof(T) * N];
    };

} // namespace wmoge
