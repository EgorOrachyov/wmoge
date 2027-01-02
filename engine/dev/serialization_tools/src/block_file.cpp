// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/serialization_tools/block_file.hpp>

#include <wmoge/serialization/cooked_file.hpp>
#include <wmoge/serialization_tools/cooking.hpp>

#include <cstring>

namespace wmoge::serialization_tools {

    Status build_block_file(reflection::ObjectView object, std::vector<byte>& out_file) {
        std::vector<byte> block;
        Diagnostics       diagnostics;
        if (!cook_object(object, {}, block, diagnostics)) {
            return StatusCode::InvalidArgument;
        }

        out_file.resize(serialization::get_cooked_file_size(block));
        return serialization::write_cooked_file(block, out_file);
    }

    Result<Span<byte>> BlockFile::load(Span<const byte> file) {
        static_assert(alignof(Chunk) == serialization::COOKED_FILE_ALIGNMENT);
        if (file.empty()) {
            return Status(StatusCode::CorruptData);
        }

        m_memory.assign((file.size() + sizeof(Chunk) - 1) / sizeof(Chunk), {});
        std::memcpy(m_memory.data(), file.data(), file.size());
        return serialization::open_cooked_file(std::as_writable_bytes(Span<Chunk>(m_memory)).first(file.size()));
    }

} // namespace wmoge::serialization_tools
