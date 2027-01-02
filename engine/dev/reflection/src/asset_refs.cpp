// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/reflection/asset_refs.hpp>

#include <algorithm>

namespace wmoge::reflection {

    namespace {

        /** @brief Walks the fields that can contain references and tracks the current path. */
        class AssetRefWalker {
        public:
            explicit AssetRefWalker(const std::function<void(const AssetRefField&)>& visitor)
                : m_visitor(&visitor) {}

            void visit(ObjectView object, bool editor_only) {
                if (!object.type().contains_asset_refs) {
                    return;
                }

                for (const MemberDescription& member : object.type().members) {
                    if (!member.contains_asset_refs) {
                        continue;
                    }

                    const usize length = m_path.size();
                    if (length) {
                        m_path += '.';
                    }

                    m_path += member.name;
                    visit(object.field(member), editor_only || member.editor_only, member.on_demand);
                    m_path.resize(length);
                }
            }

        private:
            void visit(ValueView value, bool editor_only, bool on_demand) {
                switch (value.kind()) {
                    case ValueKind::Asset:
                        if (value.get_id()) {
                            (*m_visitor)(AssetRefField(value, m_path, editor_only, on_demand));
                        }

                        break;
                    case ValueKind::Struct:
                        visit(value.object(), editor_only);
                        break;
                    case ValueKind::Optional:
                        if (value.has_value()) {
                            visit(value.value(), editor_only, on_demand);
                        }

                        break;
                    case ValueKind::Array:
                    case ValueKind::FixedArray: {
                        const usize length = m_path.size();
                        for (usize i = 0; i < value.size(); ++i) {
                            m_path += '[' + std::to_string(i) + ']';
                            visit(value.element(i), editor_only, on_demand);
                            m_path.resize(length);
                        }

                        break;
                    }
                    default:
                        break;
                }
            }

        private:
            const std::function<void(const AssetRefField&)>* m_visitor;
            std::string                                      m_path;
        };

    } // namespace

    StringId AssetRefField::asset_type() const noexcept {
        return StringId::from_string(m_value.type().asset_type);
    }

    bool AssetRefField::set(const Uuid& id, StringId type) const noexcept {
        if (id && type != asset_type()) {
            return false;
        }

        m_value.set_id(id);
        return true;
    }

    void visit_asset_refs(ObjectView object, const std::function<void(const AssetRefField&)>& visitor) {
        AssetRefWalker(visitor).visit(object, false);
    }

    std::vector<AssetRef> collect_asset_refs(ObjectView object) {
        std::vector<AssetRef> result;
        visit_asset_refs(object, [&](const AssetRefField& field) {
            const AssetRef ref{field.asset_id(), field.asset_type(), field.is_editor_only(), field.is_on_demand()};
            const auto     it = std::find_if(result.begin(), result.end(), [&](const AssetRef& other) {
                return other.id == ref.id && other.type == ref.type;
            });
            if (it == result.end()) {
                result.push_back(ref);
                return;
            }

            // References that never reach cooked data do not decide how the asset is loaded.
            if (it->editor_only == ref.editor_only) {
                it->on_demand = it->on_demand && ref.on_demand;
            } else if (it->editor_only) {
                it->on_demand = ref.on_demand;
            }

            it->editor_only = it->editor_only && ref.editor_only;
        });
        return result;
    }

} // namespace wmoge::reflection
