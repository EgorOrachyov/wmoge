// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/ecs/type_mask.hpp>

namespace wmoge::ecs {

    /** @brief Name of the list entry that applies structural changes. */
    inline constexpr StringView SYNC_NAME = "sync";

    /** @brief Entry of an ordered list. Views are borrowed while the definition is created. */
    struct SystemEntry {
        StringView                name;     ///< Registered system, at most once per world, or `sync`.
        wmoge::Optional<Parallel> parallel; ///< Replaces the registered level.
        wmoge::Optional<u32>      grain;    ///< Replaces the registered number of entities per job.
    };

    /** @brief Plain description of a kind of world, normally read from YAML. */
    struct WorldDefinitionDesc {
        StringView              name;  ///< For diagnostics.
        Span<const SystemEntry> logic; ///< Runs once per frame with a variable step.
        Span<const SystemEntry> tick;  ///< Runs in every simulation step, after `logic`.
        Span<const SystemEntry> frame; ///< Runs once per frame, after all steps.
    };

    /** @brief The lists of a world in the order in which a frame runs them. */
    enum class ListKind : u8 {
        Logic,
        Tick,
        Frame,
    };

    namespace detail {

        inline constexpr u32 LIST_COUNT = 3;

        struct NodeRecord {
            StringId            id;
            const SystemRecord* system           = nullptr; ///< Null for `sync`.
            Parallel            parallel         = Parallel::Single;
            u32                 grain            = 0;
            u32                 first_type       = 0; ///< Resolved number of each access word.
            u32                 first_dependency = 0;
            u32                 dependency_count = 0;
            u32                 receive_word     = 0; ///< Valid if the node receives messages.
            bool                has_components   = false;
            bool                has_receive      = false;
            TypeMask            required;
            TypeMask            excluded;
            TypeMask            read_components;
            TypeMask            written_components;
            TypeMask            read_data;
            TypeMask            written_data;
            TypeMask            sent;
            TypeMask            received;
        };

        struct StreamRecord {
            u32 value_size   = 0;
            u32 value_offset = 0; ///< Bytes from the start of a record to its value.
            u32 stride       = 0;
        };

    } // namespace detail

    /** @brief One entry of a list, as needed to schedule it. */
    struct SystemNode {
        StringId        name;
        bool            is_sync       = false;
        Parallel        parallel      = Parallel::Single;
        u32             grain         = 0;
        bool            has_messages  = false; ///< Preparing it groups messages, which can take longer.
        bool            runs_inactive = false;
        Span<const u32> dependencies; ///< Earlier entries it waits for, without indirect ones.
    };

    /**
     * @brief Which systems run in a world, and in which order. Immutable and shared by any number of worlds.
     * The registry must outlive the definition, and the definition its worlds.
     */
    class WorldDefinition {
    public:
        WorldDefinition(WorldDefinition&&) noexcept = default;

        [[nodiscard]] const Registry& get_registry() const noexcept { return *m_registry; }

        [[nodiscard]] u32 size(ListKind list) const noexcept {
            return m_first_node[static_cast<u32>(list) + 1] - m_first_node[static_cast<u32>(list)];
        }

        [[nodiscard]] WG_ENGINE_API SystemNode get_node(ListKind list, u32 index) const noexcept;

        /** @brief Whether two entries of a list access the same data and at least one writes it. */
        [[nodiscard]] WG_ENGINE_API bool has_conflict(ListKind list, u32 first, u32 second) const noexcept;

        // Used by worlds.
        [[nodiscard]] Span<const detail::NodeRecord> get_nodes() const noexcept { return m_nodes.as_span(); }

        [[nodiscard]] u32 get_first_node(ListKind list) const noexcept { return m_first_node[static_cast<u32>(list)]; }

        [[nodiscard]] Span<const TypeIndex> get_types(const detail::NodeRecord& node) const noexcept {
            return node.system ? m_types.as_span().subspan(node.first_type, node.system->accesses.size())
                               : Span<const TypeIndex>{};
        }

        [[nodiscard]] Span<const detail::StreamRecord> get_streams() const noexcept { return m_streams.as_span(); }

        /** @brief Return INVALID_TYPE if no system receives the message. */
        [[nodiscard]] TypeIndex get_message_stream(TypeIndex message) const noexcept {
            return m_message_streams[message];
        }

        /** @brief Return INVALID_TYPE if no system reads the removed values. */
        [[nodiscard]] TypeIndex get_removal_stream(ComponentId component) const noexcept {
            return m_removal_streams[component];
        }

    private:
        friend class detail::DefinitionBuilder;

        explicit WorldDefinition(const Registry& registry) noexcept
            : m_registry(&registry),
              m_nodes(registry.get_allocator()),
              m_types(registry.get_allocator()),
              m_dependencies(registry.get_allocator()),
              m_streams(registry.get_allocator()),
              m_message_streams(registry.get_allocator()),
              m_removal_streams(registry.get_allocator()) {}

        const Registry*             m_registry;
        Array<detail::NodeRecord>   m_nodes; ///< All lists in the order of ListKind.
        Array<TypeIndex>            m_types;
        Array<u32>                  m_dependencies;
        Array<detail::StreamRecord> m_streams;
        Array<TypeIndex>            m_message_streams;
        Array<TypeIndex>            m_removal_streams;
        u32                         m_first_node[detail::LIST_COUNT + 1] = {};
    };

    /**
     * @brief Resolve the lists, freeze the registry, check all accesses and find the systems that can overlap.
     * Logs every error with the names of the world and the system, then returns InvalidArgument.
     */
    [[nodiscard]] WG_ENGINE_API Result<WorldDefinition>
    create_definition(Registry& registry, const WorldDefinitionDesc& desc) noexcept;

} // namespace wmoge::ecs
