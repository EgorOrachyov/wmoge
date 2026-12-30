// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <bit>
#include <cstring>
#include <wmoge/schema/schema.hpp>

namespace wmoge::schema {
    const Type* TypeRegistry::find(StringId id) const noexcept {
        for (const Type* type : m_storage.first(m_count)) {
            if (type->id == id) {
                return type;
            }
        }
        return nullptr;
    }

    namespace {
        // Validate table invariants once at startup. The loader can then trust every inline offset and stride.
        bool valid_fields(Span<const Field> fields, usize size, usize alignment) noexcept {
            usize end = 0;
            for (const Field& f : fields) {
                if (!f.size || !std::has_single_bit(f.alignment) || f.alignment > alignment || f.offset % f.alignment
                    || f.size % f.alignment || f.offset < end || f.offset > size || f.size > size - f.offset) {
                    return false;
                }
                end = static_cast<usize>(f.offset) + f.size;
                switch (f.kind) {
                    case Kind::Value:
                        break;
                    case Kind::FixedString:
                        if (f.alignment != sizeof(usize) || f.size <= sizeof(usize)
                            || f.count >= f.size - sizeof(usize)) {
                            return false;
                        }
                        break;
                    case Kind::Asset:
                    case Kind::Entity:
                        if (f.size != 8 || f.alignment != 4 || (f.kind == Kind::Asset && !f.target)) {
                            return false;
                        }
                        break;
                    case Kind::Record:
                        if (!valid_fields(f.children, f.size, f.alignment)) {
                            return false;
                        }
                        break;
                    case Kind::Array:
                    case Kind::Fixed:
                    case Kind::Optional: {
                        if (f.children.size() != 1) {
                            return false;
                        }
                        const Field& child = f.children.front();
                        if (!valid_fields(f.children, child.size, 8)) {
                            return false;
                        }
                        if (f.kind == Kind::Array) {
                            if (f.size != 8 || f.alignment != 4) {
                                return false;
                            }
                        } else if (child.alignment != f.alignment
                                   || (f.kind == Kind::Fixed ? static_cast<usize>(child.size) * f.count != f.size
                                                             : child.size >= f.size)) {
                            return false;
                        }
                        break;
                    }
                    default:
                        return false;
                }
            }
            return true;
        }
    } // namespace

    Status TypeRegistry::add_module(Span<const Span<const Type>> tables) noexcept {
        const usize start = m_count;
        for (const auto table : tables) {
            if (const auto status = add(table); !status) {
                m_count = start;
                return status;
            }
        }
        return {};
    }

    Status TypeRegistry::add(Span<const Type> types) noexcept {
        if (m_frozen) {
            return StatusCode::InvalidArgument;
        }
        if (types.size() > m_storage.size() - m_count) {
            return StatusCode::OutOfCapacity;
        }
        const usize start = m_count;
        for (const Type& type : types) {
            if (type.settings) {
                for (const Type* existing : this->types()) {
                    if (existing->settings && existing->settings->section == type.settings->section) {
                        m_count = start;
                        return StatusCode::InvalidArgument;
                    }
                }
            }
            if (!type.id || !type.size || !std::has_single_bit(type.alignment) || type.alignment > 8
                || type.size % type.alignment || find(type.id)
                || !valid_fields(type.fields, type.size, type.alignment)) {
                m_count = start;
                return StatusCode::InvalidArgument;
            }
            m_storage[m_count++] = &type;
        }
        return {};
    }

    namespace {
        template<typename T>
        T read(const byte* ptr) noexcept {
            T value;
            std::memcpy(&value, ptr, sizeof(T));
            return value;
        }

        struct Walker {
            Span<byte> block;
            Bindings   bindings;
            usize      tail;
            bool       patch;

            bool visit(usize base, Span<const Field> fields) noexcept {
                for (const Field& field : fields) {
                    const usize at  = base + field.offset;
                    byte*       ptr = block.data() + at;
                    switch (field.kind) {
                        case Kind::Value:
                            break;
                        case Kind::FixedString: {
                            const auto length = read<usize>(ptr);
                            if (length > field.count || ptr[sizeof(usize) + length] != byte{}) {
                                return false;
                            }
                            break;
                        }
                        case Kind::Record:
                            if (!visit(at, field.children)) {
                                return false;
                            }
                            break;
                        case Kind::Optional: {
                            const auto present = read<u8>(ptr + field.children.front().size);
                            if (present > 1 || (present && !visit(at, field.children))) {
                                return false;
                            }
                            break;
                        }
                        case Kind::Fixed:
                        case Kind::Array: {
                            const Field& element = field.children.front();
                            usize        start   = at;
                            usize        count   = field.count;
                            if (field.kind == Kind::Array) {
                                const auto range = read<CookedArray<byte>>(ptr);
                                count            = range.count;
                                if (!count) {
                                    if (range.offset) {
                                        return false;
                                    }
                                    break;
                                }
                                start += range.offset;
                                // Depth-first payload order excludes aliases, including repeated fixup locations.
                                if (start < tail || start % element.alignment || start > block.size()
                                    || count > (block.size() - start) / element.size) {
                                    return false;
                                }
                                tail = start + count * element.size;
                            }
                            if (element.kind != Kind::Value) {
                                for (usize i = 0; i < count; ++i) {
                                    if (!visit(start + i * element.size, field.children)) {
                                        return false;
                                    }
                                }
                            }
                            break;
                        }
                        case Kind::Asset:
                        case Kind::Entity: {
                            const auto index = read<u64>(ptr);
                            if (!index) {
                                break;
                            }
                            const bool asset   = field.kind == Kind::Asset;
                            const auto handles = asset ? bindings.assets : bindings.entities;
                            if (index > handles.size()) {
                                return false;
                            }
                            if (asset) {
                                const auto record = read<AssetRecord>(
                                    block.data() + sizeof(BlockHeader) + (index - 1) * sizeof(AssetRecord)
                                );
                                if (record.type != field.target) {
                                    return false;
                                }
                            }
                            const u64 handle = handles[index - 1];
                            if (!(handle >> 32)) {
                                return false;
                            }
                            if (patch) {
                                std::memcpy(ptr, &handle, sizeof(handle));
                            }
                            break;
                        }
                    }
                }
                return true;
            }
        };
    } // namespace

    namespace {
        Status load_block(
            Span<byte>          block,
            const TypeRegistry* registry,
            const Type*         type,
            Bindings            bindings,
            const void*&        root
        ) noexcept {
            root = nullptr;
            if (block.size() < sizeof(BlockHeader) || block.size() > (usize{1} << 31)
                || reinterpret_cast<uptr>(block.data()) % 8) {
                return StatusCode::CorruptData;
            }
            const auto header = read<BlockHeader>(block.data());
            if (registry) {
                type = registry->find(header.type);
            }
            if (!type || type->id != header.type || type->layout != header.layout) {
                return StatusCode::VersionMismatch;
            }
            const usize start = sizeof(BlockHeader) + sizeof(AssetRecord) * header.asset_count;
            if (header.reserved || header.size != block.size() || header.alignment != type->alignment
                || start + type->size > block.size() || header.asset_count != bindings.assets.size()) {
                return StatusCode::CorruptData;
            }
            for (usize i = 0; i < header.asset_count; ++i) {
                const auto asset = read<AssetRecord>(block.data() + sizeof(BlockHeader) + i * sizeof(AssetRecord));
                if (!asset.id || !asset.type) {
                    return StatusCode::CorruptData;
                }
            }
            Walker walker{block, bindings, start + type->size, false};
            if (!walker.visit(start, type->fields)) {
                return StatusCode::CorruptData;
            }
            if (!bindings.assets.empty() || !bindings.entities.empty()) {
                walker.tail  = start + type->size;
                walker.patch = true;
                walker.visit(start, type->fields);
            }
            root = block.data() + start;
            return {};
        }
    } // namespace

    Status load(Span<byte> block, const TypeRegistry& registry, Bindings bindings, const void*& root) noexcept {
        return load_block(block, &registry, nullptr, bindings, root);
    }

    Status detail::load_typed(Span<byte> block, const Type& type, Bindings bindings, const void*& root) noexcept {
        return load_block(block, nullptr, &type, bindings, root);
    }
} // namespace wmoge::schema
