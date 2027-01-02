// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_id.hpp>
#include <wmoge/core/uuid.hpp>
#include <wmoge/reflection/object_view.hpp>

#include <functional>
#include <string>
#include <vector>

namespace wmoge::reflection {

    /** @brief One asset reference inside an object, borrowed for the duration of the visit. */
    class AssetRefField {
    public:
        AssetRefField(ValueView value, const std::string& path, bool editor_only, bool on_demand) noexcept
            : m_value(value),
              m_path(&path),
              m_editor_only(editor_only),
              m_on_demand(on_demand) {}

        [[nodiscard]] Uuid asset_id() const noexcept { return m_value.get_id(); }

        /** @brief Return the full name of the expected asset type. */
        [[nodiscard]] StringId asset_type() const noexcept;

        /** @brief Return the position inside the object, such as `textures[2].texture`. */
        [[nodiscard]] const std::string& path() const noexcept { return *m_path; }

        /** @brief Whether the field or one that contains it is absent from cooked data. */
        [[nodiscard]] bool is_editor_only() const noexcept { return m_editor_only; }
        [[nodiscard]] bool is_on_demand() const noexcept { return m_on_demand; }

        /** @brief Refer to another asset, or to none if the ID is null. Return false if its type does not match. */
        bool set(const Uuid& id, StringId type) const noexcept;

    private:
        ValueView          m_value;
        const std::string* m_path;
        bool               m_editor_only;
        bool               m_on_demand;
    };

    /** @brief Asset referenced at least once by an object. */
    struct AssetRef {
        Uuid     id;
        StringId type;
        bool     editor_only = false; ///< All references are absent from cooked data.
        bool     on_demand   = false; ///< No cooked reference loads the asset automatically.
    };

    /** @brief Visit every reference that is not null, in schema order. The visitor must not resize arrays. */
    void visit_asset_refs(ObjectView object, const std::function<void(const AssetRefField&)>& visitor);

    /** @brief Return each referenced asset once, in the order of its first reference. */
    [[nodiscard]] std::vector<AssetRef> collect_asset_refs(ObjectView object);

} // namespace wmoge::reflection
