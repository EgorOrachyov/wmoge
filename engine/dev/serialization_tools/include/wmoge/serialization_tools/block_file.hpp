// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/schema/schema.hpp>

#include <vector>

namespace wmoge::serialization_tools {

    /** @brief Cook an object that tools create themselves into a file. Return InvalidArgument if it is not valid. */
    [[nodiscard]] Status build_block_file(reflection::ObjectView object, std::vector<byte>& out_file);

    /** @brief Owns the memory of a cooked object read from a file. Meant for local files of tools. */
    class BlockFile {
    public:
        /** @brief Copy and check a file and return its object, which lives as long as this. */
        template<typename T>
        [[nodiscard]] Result<const T*> open(Span<const byte> file) {
            const Result<Span<byte>> block = load(file);
            if (!block) {
                return block.status();
            }

            return schema::open_block<T>(block.value());
        }

    private:
        struct alignas(64) Chunk {
            byte bytes[64];
        };

        [[nodiscard]] Result<Span<byte>> load(Span<const byte> file);

    private:
        std::vector<Chunk> m_memory;
    };

} // namespace wmoge::serialization_tools
