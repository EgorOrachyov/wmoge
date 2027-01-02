// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/math/affine.hpp>
#include <wmoge/math/transform.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/scene_tools/scene_compiler.hpp>
#include <wmoge/schema/schema.hpp>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace wmoge::scene_tools::detail {

    using serialization_tools::Diagnostics;

    inline constexpr u32 NO_NODE = ~u32{0};

    /** @brief Store the index of an expanded node in an `entity` field. Differs from every number in a file. */
    [[nodiscard]] Uuid make_entity_id(u32 node) noexcept;
    [[nodiscard]] u32 get_entity_node(const Uuid& id) noexcept;

    struct ExpandedComponent {
        const schema_tools::Description*         type = nullptr;
        std::unique_ptr<reflection::OwnedObject> object;
    };

    /** @brief Future entity with all nested prefabs and overrides applied. Parents come before their children. */
    struct ExpandedNode {
        u32                            parent = NO_NODE;
        std::vector<u64>               path; ///< Node IDs from the file to this node. The root of a prefab has none.
        Transform                      local;
        Affine3                        world_matrix;
        Transform                      world;
        bool                           is_static    = false; ///< As written in the file.
        bool                           is_moving    = true;
        bool                           is_on_demand = false;
        Persistence                    persistent   = Persistence::None;
        const SceneNode*               source       = nullptr; ///< Outermost node that creates it.
        bool                           is_direct    = false;   ///< `source` itself belongs to the compiled file.
        std::vector<ExpandedComponent> components;             ///< Sorted by name.
        u32                            line = 0;               ///< Position in the compiled file.
        std::string                    location;               ///< Position in the compiled file, for messages.
    };

    [[nodiscard]] u32 get_root(const std::vector<ExpandedNode>& nodes, u32 node) noexcept;

    /** @brief Return whether the world spawns a root node separately, so that `entity` fields cannot reach it. */
    [[nodiscard]] inline bool can_leave_file(const ExpandedNode& root, SceneFileKind kind) noexcept {
        return root.is_on_demand || (kind == SceneFileKind::Region && root.persistent == Persistence::Roaming);
    }

    /** @brief `object` field that is not null. */
    struct ObjectReference {
        u32              node = 0;
        std::string      field; ///< Component and field.
        schema::ObjectId target;
    };

    /** @brief Replaces the prefab instances of one file by their nodes. */
    class SceneExpander {
    public:
        SceneExpander(const CompilerDesc& desc, const SceneFile& file, Diagnostics& diagnostics)
            : m_desc(desc),
              m_file(file),
              m_diagnostics(diagnostics) {}

        SceneExpander(const SceneExpander&)            = delete;
        SceneExpander& operator=(const SceneExpander&) = delete;

        /** @brief Expand all nodes of the file, including on-demand objects. Return false after reporting problems. */
        [[nodiscard]] bool expand_file();

        /** @brief Expand a single instance as the root. */
        [[nodiscard]] bool expand_instance(const SceneNode& node);

        /** @brief Expanded nodes. Reading may add components. */
        [[nodiscard]] std::vector<ExpandedNode>& get_nodes() noexcept { return m_nodes; }

        [[nodiscard]] std::vector<ObjectReference> collect_object_references() const;

    private:
        /** @brief One use of a file, with the nodes that it created. */
        struct Scope {
            SceneFile                       file;
            const Scope*                    parent = nullptr;
            std::vector<u64>                path;     ///< Node IDs that lead here.
            std::unordered_map<u64, u32>    nodes;    ///< Expanded nodes by their ID in the file.
            std::unordered_map<u64, Scope*> children; ///< Prefabs by the ID of their instance.
            u32                             line = 0; ///< Position of the outermost instance.
            std::string                     location;
        };

        /** @brief Values to set after all nodes exist. Later entries win. */
        struct ValueSource {
            const Scope*         scope = nullptr;
            const SceneNode*     node  = nullptr;
            std::string          location; ///< Position in the file of the scope.
            u32                  target    = NO_NODE;
            const NodeComponent* component = nullptr;
            const NodeOverride*  item      = nullptr;
        };

        void expand_nodes(Scope& scope, const std::vector<SceneNode>& nodes, StringView list, u32 root);
        void add_node(Scope& scope, const SceneNode& node, const std::string& location, u32 root);
        void add_prefab(Scope& scope, const SceneNode& node, const std::string& location, u32 target);
        [[nodiscard]] bool finish();
        void apply_component(const ValueSource& source);
        void apply_override(const ValueSource& source);
        void resolve_entities(const ValueSource& source, reflection::ObjectView object, const std::string& location);
        void compute_transforms();
        void check_persistence();
        void report(const Scope& scope, u32 line, const std::string& location, const std::string& message);
        void report(const ExpandedNode& node, const std::string& field, const std::string& message);
        void add_problem(u32 line, const std::string& path, const std::string& message);

    private:
        const CompilerDesc&                                 m_desc;
        const SceneFile&                                    m_file;
        Diagnostics&                                        m_diagnostics;
        std::vector<ExpandedNode>                           m_nodes;
        std::vector<std::unique_ptr<Scope>>                 m_scopes;
        std::vector<ValueSource>                            m_values;
        std::set<std::tuple<u32, std::string, std::string>> m_reported; ///< Instances repeat problems of their prefab.
        bool                                                m_is_single    = false;
        bool                                                m_is_too_large = false;
    };

    /** @brief Return whether an object keeps its state, which its prefab can decide. */
    [[nodiscard]] Persistence get_persistence(const CompilerDesc& desc, const SceneNode& node);

} // namespace wmoge::scene_tools::detail
