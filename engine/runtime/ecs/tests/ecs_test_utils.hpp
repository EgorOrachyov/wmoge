// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/ecs/world.hpp>
#include <wmoge/ecs/world_definition.hpp>
#include <wmoge/ecs/world_run.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

namespace wmoge::ecs::test {

    struct Position {
        static constexpr StringView NAME = "test.position";

        f32 x = 0.0f;
        f32 y = 0.0f;
    };

    struct Velocity {
        static constexpr StringView NAME = "test.velocity";

        f32 x = 1.0f;
        f32 y = 0.0f;
    };

    /** @brief Tracks changes of single entities. */
    struct Health {
        static constexpr StringView NAME = "test.health";

        i32 value = 100;
    };

    /** @brief Accompanies a Mesh and tracks its removal. */
    struct Instance {
        static constexpr StringView NAME = "test.instance";

        u32 id = 0;
    };

    struct Mesh {
        static constexpr StringView NAME = "test.mesh";

        u64 asset = 0;
    };

    struct Target {
        static constexpr StringView NAME = "test.target";

        Entity entity;
        u32    weight = 7;
    };

    struct alignas(64) Matrix {
        static constexpr StringView NAME = "test.matrix";

        f32 values[16] = {};
    };

    struct Frozen {
        static constexpr StringView NAME = "test.frozen";
    };

    struct Damage {
        static constexpr StringView NAME = "test.damage";

        i32 amount = 0;
    };

    struct Unheard {
        static constexpr StringView NAME = "test.unheard";

        u32 value = 0;
    };

    /** @brief World data that owns memory. */
    class Journal {
    public:
        static constexpr StringView NAME = "test.journal";

        explicit Journal(Allocator& allocator) noexcept
            : values(allocator) {
            values.reserve(4096, WG_ALLOC_META("journal"));
        }

        Array<i32> values;
    };

    struct Counter {
        static constexpr StringView NAME = "test.counter";

        i32 value = 0;
    };

    class TextSink final : public LogSink {
    public:
        void write(const LogMessage& message) noexcept override {
            text.append(message.text);
            text.push_back('\n');
        }

        std::string text;
    };

    /** @brief Provides a registry with all test types and verifies that every test returns its memory. */
    class EcsTest : public ::testing::Test {
    protected:
        void SetUp() override {
            m_sequence = memory::get_allocation_sequence();
            ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
            m_pages = std::make_unique<PageAllocator>();
            ASSERT_TRUE(m_pages->initialize({
                .page_size      = WORLD_PAGE_SIZE,
                .page_alignment = MAX_ALIGNMENT,
                .max_pages      = 4096,
            }));
            m_registry = std::make_unique<Registry>(m_allocator);
            m_registry->add_component<Position>();
            m_registry->add_component<Velocity>();
            m_registry->add_component<Health>({.track_changes = true});
            m_registry->add_component<Mesh>({.companions = {component<Instance>()}});
            m_registry->add_component<Instance>({.track_removal = true});
            m_registry->add_component<Target>();
            m_registry->add_component<Matrix>();
            m_registry->add_component<Frozen>();
            m_registry->add_world_data<Journal>();
            m_registry->add_world_data<Counter>();
            m_registry->add_message<Damage>();
            m_registry->add_message<Unheard>();
        }

        void TearDown() override {
            m_world.reset();
            m_definition.reset();
            m_registry.reset();
            EXPECT_EQ(m_pages->used(), 0u);
            m_pages.reset();
            log::shutdown();
            EXPECT_EQ(memory::report_leaks_since(m_sequence), 0u);
        }

        [[nodiscard]] bool has_log(StringView text) {
            log::flush();
            return m_sink.text.find(text) != std::string::npos;
        }

        [[nodiscard]] static std::vector<SystemEntry> make_list(const std::vector<StringView>& names) {
            std::vector<SystemEntry> entries;
            for (const StringView name : names) {
                entries.push_back({.name = name});
            }

            return entries;
        }

        void define(const std::vector<SystemEntry>& tick, const std::vector<SystemEntry>& frame = {}) {
            m_world.reset();
            Result<WorldDefinition> definition =
                create_definition(*m_registry, {.name = "game", .tick = tick, .frame = frame});
            log::flush();
            ASSERT_TRUE(definition) << m_sink.text;
            m_definition = std::make_unique<WorldDefinition>(std::move(definition).value());
        }

        /** @brief Create a definition and the world used by most tests. */
        World& make_world(
            const std::vector<SystemEntry>& tick         = {},
            const std::vector<SystemEntry>& frame        = {},
            u32                             max_entities = 65'536
        ) {
            define(tick, frame);
            m_world =
                std::make_unique<World>(*m_definition, WorldDesc{.allocator = *m_pages, .max_entities = max_entities});
            return *m_world;
        }

        SystemAllocator                  m_allocator;
        TextSink                         m_sink;
        std::unique_ptr<PageAllocator>   m_pages;
        std::unique_ptr<Registry>        m_registry;
        std::unique_ptr<WorldDefinition> m_definition;
        std::unique_ptr<World>           m_world;
        u64                              m_sequence = 0;
    };

} // namespace wmoge::ecs::test
