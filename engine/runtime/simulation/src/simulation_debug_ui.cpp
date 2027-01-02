// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/simulation/simulation_debug_ui.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/debug_ui/debug_menu.hpp>
    #include <wmoge/debug_ui/debug_ui_services.hpp>
    #include <wmoge/di/service_registry.hpp>
    #include <wmoge/simulation/rendering.hpp>
    #include <wmoge/world/light_group_names.hpp>
    #include <wmoge/world/world_manager.hpp>
    #include <wmoge/world/world_services.hpp>

namespace wmoge::simulation {

    class SimulationDebugUi {
    public:
        SimulationDebugUi(debug_ui::DebugMenu& menu, world::WorldManager& worlds) noexcept
            : m_menu(menu),
              m_worlds(worlds) {}

        Status initialize() noexcept { return m_menu.add_panel("Light groups", *this); }
        void shutdown() noexcept { m_menu.remove_panels(*this); }

        void draw_debug_panel(debug_ui::DebugPanel& panel) noexcept {
            u32 number = 0;
            m_worlds.for_each([&](world::WorldHandle, world::World& world) {
                ecs::World& entities = world.get_entities();
                panel.text("World {}", ++number);
                for (const auto& group : entities.get_data<world::LightGroupNames>().groups) {
                    auto&          look       = entities.get_data<WorldLook>();
                    LightGroupLook group_look = look.get_light_group(group.id);
                    if (panel.slider(group.name, group_look.brightness, 0.0f, 2.0f)) {
                        look.set_light_group(group.id, group_look.color, group_look.brightness);
                    }
                }
            });
        }

    private:
        debug_ui::DebugMenu& m_menu;
        world::WorldManager& m_worlds;
    };

} // namespace wmoge::simulation

template<>
struct wmoge::di::ServiceTraits<wmoge::simulation::SimulationDebugUi> {
    static constexpr StringView NAME = "simulation.debug_ui";
};

namespace wmoge::simulation {

    void register_debug_ui(di::ServiceRegistry& registry) {
        registry.bind<SimulationDebugUi>().to_self().with<debug_ui::DebugMenu, world::WorldManager>().lifecycle();
        registry.require<SimulationDebugUi>();
    }

} // namespace wmoge::simulation

#endif
