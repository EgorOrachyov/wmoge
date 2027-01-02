// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>
#include <wmoge/schema_tools/description.hpp>

#include <string>

namespace wmoge::serialization_tools {

    /** @brief Parse a decimal integer of a signed or unsigned type. Return false if it does not fit. */
    [[nodiscard]] bool parse_integer(StringView text, const schema_tools::ValueDescription& type, u64& out_value);

    /** @brief Parse a finite number and round it to `f32` or `f64` as given by the type. */
    [[nodiscard]] bool parse_float(StringView text, const schema_tools::ValueDescription& type, f64& out_value);

    /** @brief Parse the canonical text form of a UUID. */
    [[nodiscard]] bool parse_uuid(StringView text, Uuid& out_id);

    [[nodiscard]] std::string format_integer(u64 value, const schema_tools::ValueDescription& type);

    /** @brief Return the shortest text that gives the same number when parsed. */
    [[nodiscard]] std::string format_float(f64 value, const schema_tools::ValueDescription& type);

    [[nodiscard]] std::string format_uuid(const Uuid& id);

    /** @brief Parse the number of a node. Zero is not valid. */
    [[nodiscard]] bool parse_node_id(StringView text, Uuid& out_id);

    [[nodiscard]] bool is_utf8(StringView text) noexcept;

} // namespace wmoge::serialization_tools
