// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/hash_map.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/component.hpp>
#include <wmoge/ecs/context.hpp>
#include <wmoge/ecs/query.hpp>
#include <wmoge/ecs/type_mask.hpp>

#include <initializer_list>
#include <memory>

namespace wmoge::ecs {

    class WorldDefinition;

    /** @brief What one job of a system processes. */
    enum class Parallel : u8 {
        Single,     ///< All entities. Always runs, even without entities.
        Archetypes, ///< One archetype.
        Chunks,     ///< Several chunks, up to a number of entities.
        Entities,   ///< A few entities.
    };

    struct ComponentOptions {
        bool track_changes = false;                ///< Record changes of single entities instead of whole chunks.
        bool track_removal = false;                ///< Keep the last value of removed components for Removed<T>.
        std::initializer_list<TypeKey> companions; ///< Components that always accompany this one. Copied.
    };

    struct SystemOptions {
        Parallel parallel      = Parallel::Chunks; ///< A list can override it.
        u32      grain         = 0;                ///< Entities per job. Zero uses a default. A list can override it.
        bool     runs_inactive = false;            ///< Also run in an inactive world, for example to free objects.
    };

    /** @brief Registered component, for tools and scripts that work with raw memory. */
    struct ComponentInfo {
        TypeKey  key;
        u32      size          = 0; ///< Bytes, zero for a tag.
        u32      alignment     = 1;
        bool     track_changes = false;
        bool     track_removal = false;
        TypeMask companions; ///< Includes companions of companions. Complete once the registry is frozen.
    };

    namespace detail {

        class DefinitionBuilder;

        using ConstructFunction = void (*)(void* values, u32 count) noexcept;
        using ErasedFunction    = void (*)();
        using InvokeFunction    = void (*)(ErasedFunction function, Context& context, const SystemBatch& batch);

        struct ComponentRecord {
            ComponentInfo     info;
            ConstructFunction construct = nullptr; ///< Write default values.
        };

        struct WorldDataRecord {
            TypeKey key;
            u32     size                                                   = 0;
            u32     alignment                                              = 0;
            void (*construct)(void* object, Allocator& allocator) noexcept = nullptr;
            void (*destroy)(void* object) noexcept                         = nullptr;
        };

        struct MessageRecord {
            TypeKey key;
            u32     size      = 0;
            u32     alignment = 0;
        };

        struct SystemRecord {
            StringId           id;
            ErasedFunction     function = nullptr;
            InvokeFunction     invoke   = nullptr;
            Span<const Access> accesses; ///< Static storage.
            SystemOptions      options;
        };

        struct CompanionRecord {
            TypeKey component;
            TypeKey companion;
        };

        template<typename... Words>
        void invoke_system(ErasedFunction function, Context& context, const SystemBatch& batch) {
            reinterpret_cast<void (*)(Context&, Query<Words...>)>(function)(context, Query<Words...>(batch));
        }

        inline void invoke_simple(ErasedFunction function, Context& context, const SystemBatch&) {
            reinterpret_cast<void (*)(Context&)>(function)(context);
        }

    } // namespace detail

    /**
     * @brief Everything that worlds can consist of, identified by name.
     *
     * Fill it on one thread during initialization. Creating the first WorldDefinition freezes it. Invalid registrations
     * are logged and make every WorldDefinition fail. The allocator also serves definitions and worlds.
     */
    class Registry {
    public:
        explicit Registry(Allocator& allocator) noexcept
            : m_allocator(allocator),
              m_components(allocator),
              m_companions(allocator),
              m_world_data(allocator),
              m_messages(allocator),
              m_systems(allocator),
              m_component_ids(allocator),
              m_world_data_ids(allocator),
              m_message_ids(allocator),
              m_system_ids(allocator) {}

        Registry(const Registry&)            = delete;
        Registry& operator=(const Registry&) = delete;

        template<Component T>
        void add_component(const ComponentOptions& options = {}) noexcept {
            const ComponentInfo info{
                .key           = TYPE_KEY<T>,
                .size          = std::is_empty_v<T> ? 0 : static_cast<u32>(sizeof(T)),
                .alignment     = static_cast<u32>(alignof(T)),
                .track_changes = options.track_changes && !std::is_empty_v<T>,
                .track_removal = options.track_removal,
                .companions    = {},
            };
            add_component(
                {
                    .info = info,
                    .construct =
                        [](void* values, u32 count) noexcept {
                            std::uninitialized_value_construct_n(static_cast<T*>(values), count);
                        },
                },
                {options.companions.begin(), options.companions.size()}
            );
        }

        /** @brief Let one component always accompany another, which may belong to a different module. */
        template<Component T, Component Companion>
        void add_companion() noexcept {
            add_companion({TYPE_KEY<T>, TYPE_KEY<Companion>});
        }

        template<WorldData T>
        void add_world_data() noexcept {
            add_world_data({
                .key       = TYPE_KEY<T>,
                .size      = static_cast<u32>(sizeof(T)),
                .alignment = static_cast<u32>(alignof(T)),
                .construct =
                    [](void* object, [[maybe_unused]] Allocator& allocator) noexcept {
                        if constexpr (std::is_nothrow_constructible_v<T, Allocator&>) {
                            std::construct_at(static_cast<T*>(object), allocator);
                        } else {
                            std::construct_at(static_cast<T*>(object));
                        }
                    },
                .destroy = [](void* object) noexcept { std::destroy_at(static_cast<T*>(object)); },
            });
        }

        template<Message M>
        void add_message() noexcept {
            add_message({
                .key       = TYPE_KEY<M>,
                .size      = static_cast<u32>(sizeof(M)),
                .alignment = static_cast<u32>(alignof(M)),
            });
        }

        template<typename... Words>
        void
        add(StringId name, void (*function)(Context&, Query<Words...>), const SystemOptions& options = {}) noexcept {
            add_system({
                .id       = name,
                .function = reinterpret_cast<detail::ErasedFunction>(function),
                .invoke   = &detail::invoke_system<Words...>,
                .accesses = Query<Words...>::ACCESSES,
                .options  = options,
            });
        }

        /** @brief System without a query. It always runs once. */
        void add(StringId name, void (*function)(Context&)) noexcept {
            add_system({
                .id       = name,
                .function = reinterpret_cast<detail::ErasedFunction>(function),
                .invoke   = &detail::invoke_simple,
                .accesses = {},
                .options  = {.parallel = Parallel::Single},
            });
        }

        [[nodiscard]] bool is_frozen() const noexcept { return m_is_frozen; }
        [[nodiscard]] Allocator& get_allocator() const noexcept { return m_allocator; }

        /** @brief Return INVALID_COMPONENT if no component has this name. */
        [[nodiscard]] WG_ENGINE_API ComponentId find_component(StringId name) const noexcept;
        [[nodiscard]] WG_ENGINE_API const ComponentInfo& get_component_info(ComponentId component) const noexcept;
        [[nodiscard]] u32 get_component_count() const noexcept { return static_cast<u32>(m_components.size()); }

        // Used by definitions and worlds.
        [[nodiscard]] Span<const detail::ComponentRecord> get_components() const noexcept {
            return m_components.as_span();
        }

        [[nodiscard]] Span<const detail::WorldDataRecord> get_world_data() const noexcept {
            return m_world_data.as_span();
        }

        [[nodiscard]] Span<const detail::MessageRecord> get_messages() const noexcept { return m_messages.as_span(); }

        /** @brief Return the number of a registered type. An unknown one is fatal. */
        [[nodiscard]] WG_ENGINE_API ComponentId get_component(const TypeKey& key) const noexcept;
        [[nodiscard]] WG_ENGINE_API TypeIndex get_world_data(const TypeKey& key) const noexcept;
        [[nodiscard]] WG_ENGINE_API TypeIndex get_message(const TypeKey& key) const noexcept;

    private:
        friend class detail::DefinitionBuilder;

        using TypeTable = HashMap<StringId, TypeIndex>;

        WG_ENGINE_API void
        add_component(const detail::ComponentRecord& record, Span<const TypeKey> companions) noexcept;
        WG_ENGINE_API void add_companion(const detail::CompanionRecord& record) noexcept;
        WG_ENGINE_API void add_world_data(const detail::WorldDataRecord& record) noexcept;
        WG_ENGINE_API void add_message(const detail::MessageRecord& record) noexcept;
        WG_ENGINE_API void add_system(const detail::SystemRecord& record) noexcept;
        [[nodiscard]] bool check(const TypeKey& key, const TypeTable& table, usize size) noexcept;
        void freeze() noexcept;

    private:
        Allocator&                     m_allocator;
        Array<detail::ComponentRecord> m_components;
        Array<detail::CompanionRecord> m_companions; ///< Resolved when the registry freezes.
        Array<detail::WorldDataRecord> m_world_data;
        Array<detail::MessageRecord>   m_messages;
        Array<detail::SystemRecord>    m_systems;
        TypeTable                      m_component_ids;
        TypeTable                      m_world_data_ids;
        TypeTable                      m_message_ids;
        HashMap<StringId, u32>         m_system_ids;
        bool                           m_is_frozen  = false;
        bool                           m_has_errors = false;
    };

} // namespace wmoge::ecs
