// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/reflection/object_view.hpp>

#include <vector>

namespace wmoge::cooking {

    /** @brief Computes a hash of several values. Each one is stored so that different lists never look the same. */
    class KeyBuilder {
    public:
        void add(u64 value);
        void add(StringView text);
        void add(Span<const byte> data);
        void add(const Fingerprint& fingerprint);

        /** @brief Add names and values of all fields. Fields missing in a file count with their current default. */
        void add(reflection::ObjectView object);

        [[nodiscard]] Fingerprint finish() const { return compute_fingerprint(m_data); }

    private:
        void add(reflection::ValueView value);

    private:
        std::vector<byte> m_data;
    };

} // namespace wmoge::cooking
