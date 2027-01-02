// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_view.hpp>
#include <wmoge/schema_tools/description.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <functional>
#include <map>
#include <string>

namespace wmoge::scene_tools {

    /** @brief Components of the engine and all plugins that nodes can have. Fill it before use on other threads. */
    class ComponentRegistry {
    public:
        /** @brief Return false after reporting a type that is not a component or already registered. */
        [[nodiscard]] bool add(const schema_tools::Description& type, serialization_tools::Diagnostics& diagnostics);

        /** @brief Register the editable type of a component. */
        template<typename Source>
        [[nodiscard]] bool add(serialization_tools::Diagnostics& diagnostics) {
            return add(schema_tools::description_of<Source>(), diagnostics);
        }

        /** @brief Register the components of `simulation`. Those of `world` follow from the nodes. */
        [[nodiscard]] bool add_engine_components(serialization_tools::Diagnostics& diagnostics);

        /** @brief Return the component with a full schema name, or null. */
        [[nodiscard]] const schema_tools::Description* find(StringView name) const noexcept;

    private:
        std::map<std::string, const schema_tools::Description*, std::less<>> m_types;
    };

} // namespace wmoge::scene_tools
