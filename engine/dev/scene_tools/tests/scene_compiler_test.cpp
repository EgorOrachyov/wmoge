// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "scene_test_utils.hpp"

#include <wmoge/simulation/components.generated.hpp>

#include <algorithm>
#include <numbers>

namespace wmoge::scene_test {

    namespace {

        class SceneCompilerTest : public ::testing::Test {
        protected:
            void SetUp() override { add_components(m_components); }

            /** @brief Read a file and keep it for others. Return its problems. */
            std::string add(SceneFileKind kind, u8 id, const std::string& data) {
                Entry& entry = m_files[make_id(id)];
                entry.path   = "file_" + std::to_string(id);
                serialization_tools::Document document;
                Diagnostics                   diagnostics;
                if (document.parse(entry.path, make_file(kind, id, data), diagnostics)) {
                    static_cast<void>(read_scene(document, kind, m_components, entry.document, diagnostics));
                }

                return diagnostics.to_string();
            }

            std::string add_region(u8 id, const std::string& data) { return add(SceneFileKind::Region, id, data); }
            std::string add_prefab(u8 id, const std::string& data) { return add(SceneFileKind::Prefab, id, data); }

            [[nodiscard]] SceneFile get_file(u8 id) const {
                const Entry& entry = m_files.at(make_id(id));
                return {.id = make_id(id), .path = entry.path, .document = &entry.document};
            }

            template<typename Source, typename Function>
            [[nodiscard]] std::string compile(Function function, u8 id, Source& out_result) {
                Diagnostics diagnostics;
                diagnostics.file = std::string(get_file(id).path);
                const bool is_ok = function({m_components, m_find_file}, get_file(id), out_result, diagnostics);
                EXPECT_EQ(is_ok, diagnostics.empty());
                return diagnostics.to_string();
            }

            [[nodiscard]] std::string compile(u8 id, world::RegionSource& out_region) {
                return compile(&compile_region, id, out_region);
            }

            [[nodiscard]] std::string compile(u8 id, world::PrefabSource& out_prefab) {
                return compile(&compile_prefab, id, out_prefab);
            }

            [[nodiscard]] std::string compile(u8 id, world::SceneSource& out_scene) {
                return compile(&compile_scene, id, out_scene);
            }

            static void expect_contains(const std::string& text, std::initializer_list<const char*> parts) {
                std::string missing;
                for (const char* const part : parts) {
                    missing += text.find(part) == std::string::npos ? std::string(part) + '\n' : "";
                }

                EXPECT_EQ(missing, "") << "not found in\n" << text;
            }

            struct Entry {
                std::string   path;
                SceneDocument document;
            };

            ComponentRegistry               m_components;
            std::map<asset::AssetId, Entry> m_files;
            SceneFileFinder m_find_file = [this](asset::AssetId id, SceneFileKind kind) -> std::optional<SceneFile> {
                const auto it = m_files.find(id);
                if (it == m_files.end() || it->second.document.kind != kind) {
                    return {};
                }

                return SceneFile{.id = id, .path = it->second.path, .document = &it->second.document};
            };

            /** @brief Lamp with a bulb, and a door that contains the lamp as node 3. */
            void add_door_prefabs() {
                ASSERT_EQ(
                    add_prefab(1, R"(  nodes:
    - { id: 1, name: lamp, components: { wmoge.scene_test.Usable: {} } }
    - { id: 2, name: bulb, parent: 1, transform: { translation: [0, 1, 0] },
        components: { wmoge.scene_test.Light: { intensity: 200 } } }
)"),
                    ""
                );
                ASSERT_EQ(
                    add_prefab(
                        2,
                        R"(  nodes:
    - { id: 2, name: panel, parent: 1, transform: { translation: [1, 0, 0] } }
    - { id: 1, name: door, components: { wmoge.scene_test.Door: { panel: 2, light: 3 } } }
    - { id: 3, name: light, parent: 1, transform: { translation: [0, 3, 0] }, prefab: )"
                            + id_text(1) + R"(,
        overrides: [ { node: [2], component: wmoge.scene_test.Light, set: { intensity: 300, range: 5 } } ] }
)"
                    ),
                    ""
                );
            }
        };

        TEST_F(SceneCompilerTest, WritesFilesWithoutChangingThem) {
            const std::string prefab = id_text(1);
            const std::string data   = R"(  regions:
    - name: lobby
      file: )" + id_text(9) + R"(
      load: Start
  nodes:
    - id: 17
      name: desk
      transform:
        translation: [2, 0, 5]
      static: true
      components:
        wmoge.scene_test.Light:
          range: 10
        wmoge.scene_test.Usable: {}
    - id: 18
      parent: 17
      prefab: )" + prefab + R"(
      persistent: Fixed
      overrides:
        - node: [3, 2]
          component: wmoge.scene_test.Light
          set:
            intensity: 400
  on_demand:
    - id: 10
      name: anna
      prefab: )" + prefab + "\n";
            ASSERT_EQ(add(SceneFileKind::Scene, 5, data), "");
            std::string text;
            Diagnostics diagnostics;
            ASSERT_TRUE(
                write_scene(*get_file(5).document, make_id(5), serialization_tools::TextFormat::Yaml, text, diagnostics)
            );

            // Reading the result gives the same text again, including values that are equal to the defaults.
            serialization_tools::Document parsed;
            ASSERT_TRUE(parsed.parse("again", text, diagnostics)) << diagnostics.to_string() << text;
            SceneDocument document;
            ASSERT_TRUE(read_scene(parsed, SceneFileKind::Scene, m_components, document, diagnostics))
                << diagnostics.to_string() << text;
            std::string again;
            ASSERT_TRUE(write_scene(document, make_id(5), serialization_tools::TextFormat::Yaml, again, diagnostics));
            EXPECT_EQ(text, again);
            expect_contains(text, {"static: true", "range: 10", "wmoge.scene_test.Usable: {}", "node: [3, 2]"});
            EXPECT_EQ(document.nodes[1].overrides[0].target.node, (std::vector<u64>{3, 2}));
            EXPECT_EQ(document.on_demand[0].prefab(), make_id(1));
        }

        TEST_F(SceneCompilerTest, ReportsAllProblemsOfAFile) {
            const std::string text = add_region(1, R"(  bounds: [ { min: [0, 0, 0], max: [1, 0, 1] } ]
  other: 1
  nodes:
    - { id: 1, parent: 2, components: { wmoge.scene_test.Light: { brightness: 1 } } }
    - { id: 2, parent: 1, static: yes }
    - { id: 2, components: { game.Missing: {}, wmoge.world.Parent: {} } }
    - { parent: 8, components: { wmoge.scene_test.Door: { panel: 9 } } }
    - { id: 5, transform: { rotation: [0, 0, 0, 2] }, overrides: [ { node: [1], component: wmoge.scene_test.Light } ] }
    - { id: 6, prefab: )" + id_text(3) + R"(, components: { wmoge.scene_test.Usable: {} } }
)");
            expect_contains(
                text,
                {"file_1:6: error: other: unknown field",
                 "bounds[0]: the minimum must be less",
                 "nodes[0].components.wmoge.scene_test.Light.brightness: unknown field",
                 "nodes[0].parent: the node is its own ancestor",
                 "file_1:9: error: nodes[1].static: expected true or false",
                 "nodes[2].id: the ID 2 is already in use",
                 "nodes[2].components.game.Missing: the component game.Missing is unknown",
                 "nodes[2].components.wmoge.world.Parent: this component follows from",
                 "nodes[3].id: a number greater than zero is required",
                 "nodes[3].parent: the node 8 does not exist",
                 "nodes[3].components.wmoge.scene_test.Door.panel: the node 9 does not exist",
                 "nodes[4].transform.rotation: expected a quaternion of length one",
                 "nodes[4].overrides: only instances of a prefab have overrides",
                 "nodes[4].overrides[0].set: expected a map",
                 "nodes[5].components: an instance cannot add components"}
            );
            expect_contains(
                add_prefab(2, "  nodes: [ { id: 1 }, { id: 2 } ]\n"),
                {"exactly one node without a parent"}
            );
            expect_contains(
                add_prefab(2, "  nodes: [ { id: 1, static: true } ]\n"),
                {"nodes[0]: the root of a prefab has no transform and is not static"}
            );
            expect_contains(
                add(SceneFileKind::Scene, 3, "  on_demand: [ { id: 1, transform: { translation: [1, 0, 0] } } ]\n"),
                {"on_demand[0].prefab: a value is required", "on_demand[0]: an on-demand object has only"}
            );
        }

        TEST_F(SceneCompilerTest, ExpandsNestedPrefabsWithOverrides) {
            add_door_prefabs();
            ASSERT_EQ(
                add_region(
                    3,
                    R"(  nodes:
    - { id: 40, prefab: )"
                        + id_text(2) + R"(, transform: { translation: [10, 0, 0] },
        overrides: [ { node: [1], component: wmoge.scene_test.Door, set: { speed: 0.5 } },
                     { node: [3, 2], component: wmoge.scene_test.Light, set: { intensity: 400 } } ] }
    - { id: 41, prefab: )"
                        + id_text(2) + R"( }
)"
                ),
                ""
            );
            world::RegionSource region;
            ASSERT_EQ(compile(3, region), "");
            const EntityReader     reader(region.entities);
            const std::vector<u32> doors  = reader.find_all(Door::NAME);
            const std::vector<u32> lights = reader.find_all(Light::NAME);
            ASSERT_EQ(reader.get_count(), 8u);
            ASSERT_EQ(doors.size(), 2u);
            ASSERT_EQ(lights.size(), 2u);

            // The outermost override wins, and fields without one follow the inner files.
            EXPECT_EQ(reader.get<Door>(doors[0]).speed, 0.5f);
            EXPECT_EQ(reader.get<Door>(doors[1]).speed, 1.5f);
            EXPECT_EQ(reader.get<Light>(lights[0]).intensity, 400.0f);
            EXPECT_EQ(reader.get<Light>(lights[0]).range, 5.0f);
            EXPECT_EQ(reader.get<Light>(lights[1]).intensity, 300.0f);

            // Entity fields lead to the nodes of the same instance.
            for (usize i = 0; i < 2; ++i) {
                const Door door  = reader.get<Door>(doors[i]);
                const u32  panel = static_cast<u32>(door.panel.handle().hash()) - 1;
                const u32  lamp  = static_cast<u32>(door.light.value.handle().hash()) - 1;
                const f32  x     = i ? 0.0f : 10.0f;
                EXPECT_EQ(door.light.present, 1);
                EXPECT_EQ(reader.get<world::Transform>(panel).value.translation, Vec3(x + 1, 0, 0));
                EXPECT_EQ(reader.get<world::Transform>(lamp).value.translation, Vec3(x, 3, 0));
                EXPECT_EQ(reader.get<world::Parent>(lamp).entity.handle().hash(), doors[i] + 1);
                EXPECT_TRUE(reader.has(lamp, Usable::NAME));
                EXPECT_EQ(reader.get<world::Parent>(lights[i]).entity.handle().hash(), lamp + 1);
                EXPECT_EQ(reader.get<world::Transform>(lights[i]).value.translation, Vec3(x, 4, 0));
            }
        }

        TEST_F(SceneCompilerTest, VariantsAndInstancesShareTheRoot) {
            add_door_prefabs();
            ASSERT_EQ(
                add_prefab(
                    4,
                    R"(  nodes:
    - { id: 7, prefab: )"
                        + id_text(2) + R"(,
        overrides: [ { node: [1], component: wmoge.scene_test.Door, set: { speed: 3 } } ] }
    - { id: 8, parent: 7, components: { wmoge.scene_test.Usable: {} } }
)"
                ),
                ""
            );

            // The root is reachable through each file that it passes.
            for (const std::string path : {"[7]", "[7, 1]"}) {
                ASSERT_EQ(
                    add_region(
                        3,
                        R"(  nodes:
    - { id: 40, prefab: )" + id_text(4)
                            + ", overrides: [ { node: " + path
                            + R"(, component: wmoge.scene_test.Door, set: { speed: 4 } } ] }
)"
                    ),
                    ""
                );
                world::RegionSource region;
                ASSERT_EQ(compile(3, region), "");
                const EntityReader     reader(region.entities);
                const std::vector<u32> doors = reader.find_all(Door::NAME);
                ASSERT_EQ(doors.size(), 1u);
                EXPECT_EQ(reader.get_count(), 5u);
                EXPECT_EQ(reader.get<Door>(doors[0]).speed, 4.0f);
            }

            world::PrefabSource prefab;
            ASSERT_EQ(compile(4, prefab), "");
            const EntityReader reader(prefab.entities);
            EXPECT_EQ(reader.get<Door>(0).speed, 3.0f);
            EXPECT_FALSE(reader.has(0, world::Parent::NAME));
        }

        TEST_F(SceneCompilerTest, ReportsInvalidInstances) {
            add_door_prefabs();
            ASSERT_EQ(add_prefab(5, "  nodes: [ { id: 1, prefab: " + id_text(6) + " } ]\n"), "");
            ASSERT_EQ(add_prefab(6, "  nodes: [ { id: 1 }, { id: 2, parent: 1, prefab: " + id_text(5) + " } ]\n"), "");
            ASSERT_EQ(
                add_region(
                    3,
                    R"(  nodes:
    - { id: 1, prefab: )"
                        + id_text(5) + R"( }
    - { id: 2, prefab: )"
                        + id_text(77) + R"( }
)"
                ),
                ""
            );
            world::RegionSource region;
            expect_contains(
                compile(3, region),
                {"file_3:6: error: nodes[0]: in file_6:5: nodes[1].prefab: a prefab contains itself: file_5 "
                 "-> "
                 "file_6 -> file_5",
                 "file_3:7: error: nodes[1].prefab: the prefab does not exist or has problems"}
            );

            ASSERT_EQ(
                add_region(3, R"(  nodes:
    - id: 1
      prefab: )" + id_text(2) + R"(
      overrides:
        - { node: [9], component: wmoge.scene_test.Door, set: { speed: 1 } }
        - { node: [1, 2], component: wmoge.scene_test.Door, set: { speed: 1 } }
        - { node: [1], component: wmoge.scene_test.Light, set: { range: 1 } }
        - { node: [1], component: wmoge.scene_test.Door, set: { size: 1, speed: fast } }
)"),
                ""
            );
            expect_contains(
                compile(3, region),
                {"file_3:9: error: nodes[0].overrides[0]: the prefab has no node [9]",
                 "nodes[0].overrides[1]: the prefab has no node [1, 2]",
                 "nodes[0].overrides[2]: the node [1] has no component wmoge.scene_test.Light. Overrides change only",
                 "file_3:12: error: nodes[0].overrides[3].set.size: unknown field",
                 "nodes[0].overrides[3].set.speed: 'fast' is not a valid f32"}
            );
        }

        TEST_F(SceneCompilerTest, OnlyMovingNodesKeepTheirParent) {
            const f32         half = std::numbers::sqrt2_v<f32> / 2;
            const std::string turn = "[0, " + std::to_string(half) + ", 0, " + std::to_string(half) + "]";
            ASSERT_EQ(
                add_region(
                    1,
                    R"(  nodes:
    - { id: 1, static: true, transform: { translation: [5, 0, 0], rotation: )"
                        + turn + R"(, scale: [2, 2, 2] } }
    - { id: 2, static: true, parent: 1, transform: { translation: [0, 0, 1] }, components: { wmoge.scene_test.Light: { range: 2 } } }
    - { id: 3, parent: 2, transform: { translation: [0, 0, 1] }, components: { wmoge.scene_test.Light: { range: 3 } } }
    - { id: 4, static: true, parent: 3, components: { wmoge.scene_test.Light: { range: 4 } } }
)"
                ),
                ""
            );
            world::RegionSource region;
            ASSERT_EQ(compile(1, region), "");
            const EntityReader     reader(region.entities);
            const std::vector<u32> lights = reader.find_all(Light::NAME);
            ASSERT_EQ(lights.size(), 3u);
            std::map<int, u32> by_range;
            for (const u32 entity : lights) {
                by_range[static_cast<int>(reader.get<Light>(entity).range)] = entity;
            }

            // Turned by 90 degrees and scaled by two, the Z axis of the parent points along X.
            const auto fixed = reader.get<world::Transform>(by_range[2]).value;
            EXPECT_NEAR(fixed.translation.x, 7.0f, 1e-4f);
            EXPECT_NEAR(fixed.translation.z, 0.0f, 1e-4f);
            EXPECT_NEAR(fixed.scale.x, 2.0f, 1e-4f);
            EXPECT_FALSE(reader.has(by_range[2], world::Parent::NAME));
            EXPECT_TRUE(reader.has(by_range[2], world::Static::NAME));

            // A moving child of a static node starts at its place without a parent. Its own child moves with it.
            EXPECT_NEAR(reader.get<world::Transform>(by_range[3]).value.translation.x, 9.0f, 1e-4f);
            EXPECT_FALSE(reader.has(by_range[3], world::Parent::NAME));
            EXPECT_EQ(reader.get<world::Parent>(by_range[4]).entity.handle().hash(), by_range[3] + 1);
            EXPECT_FALSE(reader.has(by_range[3], world::Static::NAME));
            EXPECT_FALSE(reader.has(by_range[4], world::Static::NAME)) << "It is carried, although marked";

            ASSERT_EQ(
                add_region(1, R"(  nodes:
    - { id: 1, static: true, transform: { scale: [1, 1, 5] } }
    - { id: 2, static: true, parent: 1, transform: { rotation: [0, 0.38268343, 0, 0.92387953] } }
)"),
                ""
            );
            expect_contains(
                compile(1, region),
                {"file_1:7: error: nodes[1].transform: the parents of the node [2] scale"}
            );
        }

        TEST_F(SceneCompilerTest, OnlyFixedLightsAreFullyBaked) {
            Diagnostics diagnostics;
            ASSERT_TRUE(m_components.add_engine_components(diagnostics)) << diagnostics.to_string();
            const std::string light = ", components: { wmoge.simulation.Light: { bake: Full } } }\n";
            ASSERT_EQ(add_region(1, "  nodes:\n    - { id: 1, static: true" + light + "    - { id: 2" + light), "");
            ASSERT_EQ(add_prefab(2, "  nodes:\n    - { id: 1" + light), "");
            world::RegionSource region;
            ASSERT_EQ(compile(1, region), "");
            const EntityReader reader(region.entities);
            usize              full_count = 0;
            for (const u32 entity : reader.find_all(simulation::Light::NAME)) {
                EXPECT_EQ(reader.get<simulation::Light>(entity).color, (Color{1.0f, 1.0f, 1.0f, 1.0f}))
                    << "The default";
                full_count += reader.get<simulation::Light>(entity).bake == simulation::LightBake::Full ? 1 : 0;
            }

            EXPECT_EQ(full_count, 1u);
            world::PrefabSource prefab;
            ASSERT_EQ(compile(2, prefab), "");
            EXPECT_EQ(EntityReader(prefab.entities).get<simulation::Light>(0).bake, simulation::LightBake::Indirect);
        }

        TEST_F(SceneCompilerTest, ScenesCheckLightGroups) {
            Diagnostics diagnostics;
            ASSERT_TRUE(m_components.add_engine_components(diagnostics)) << diagnostics.to_string();
            constexpr const char* LAMP = "wmoge.simulation.Light: { light_group: ";
            ASSERT_EQ(
                add_prefab(1, std::string("  nodes:\n    - { id: 1, components: { ") + LAMP + "ward } } }\n"),
                ""
            );
            ASSERT_EQ(
                add_region(
                    2,
                    "  nodes:\n    - { id: 1, prefab: " + id_text(1) + " }\n    - { id: 2, components: { " + LAMP
                        + "exits } } }\n"
                ),
                ""
            );
            const auto make_scene = [&](const std::string& groups) {
                return "  light_groups: [" + groups + "]\n  regions:\n    - { name: a, file: " + id_text(2)
                       + " }\n  nodes:\n    - { id: 1, components: { " + LAMP
                       + "\"\" }, wmoge.simulation.MeshRenderer: { light_group: ward } } }\n";
            };
            world::SceneSource scene;
            ASSERT_EQ(add(SceneFileKind::Scene, 3, make_scene("ward, exits")), "");
            EXPECT_EQ(compile(3, scene), "");
            EXPECT_EQ(scene.light_groups, (std::vector<std::string>{"ward", "exits"}));

            ASSERT_EQ(add(SceneFileKind::Scene, 4, make_scene("exit")), "");
            expect_contains(
                compile(4, scene),
                {"nodes[0]: the scene has no light group 'ward'",
                 "nodes[0]: the scene has no light group 'ward'",
                 "nodes[1]: the scene has no light group 'exits'"}
            );
            expect_contains(
                add(SceneFileKind::Scene, 5, make_scene("a, b, c, d, e, e, \"\"")),
                {"at most 6 light groups",
                 "light_groups[5]: a light group needs",
                 "light_groups[6]: a light group needs"}
            );
        }

        TEST_F(SceneCompilerTest, OnlyPersistentObjectsKeepTheirId) {
            ASSERT_EQ(
                add_prefab(1, R"(  nodes:
    - { id: 1, persistent: Fixed }
    - { id: 2, parent: 1, persistent: Fixed }
    - { id: 3, parent: 1 }
)"),
                ""
            );
            ASSERT_EQ(add_prefab(2, "  nodes: [ { id: 4, prefab: " + id_text(1) + " } ]\n"), "");
            const std::string data =
                "  nodes:\n    - { id: 40, name: NAME, prefab: " + id_text(2) + " }\n    - { id: 41 }\n";
            ASSERT_EQ(add_region(3, data), "");
            world::RegionSource region;
            ASSERT_EQ(compile(3, region), "");
            const EntityReader reader(region.entities);
            const u64          root_path[]  = {40};
            const u64          child_path[] = {40, 4, 2};
            ASSERT_EQ(region.persistent.size(), 2u);
            EXPECT_EQ(region.persistent[0].id, world::make_object_id(make_id(3).uuid(), root_path));
            EXPECT_EQ(region.persistent[1].id, world::make_object_id(make_id(3).uuid(), child_path));
            for (const world::PersistentEntity& object : region.persistent) {
                EXPECT_EQ(reader.get<world::PersistentObject>(object.entity).id, object.id);
            }

            EXPECT_EQ(reader.find_all(world::PersistentObject::NAME).size(), 2u);

            // Spawned objects derive the same IDs from that of their root.
            world::PrefabSource prefab;
            ASSERT_EQ(compile(2, prefab), "");
            ASSERT_EQ(prefab.persistent.size(), 2u);
            EXPECT_EQ(prefab.persistent[0].entity, 0u);
            EXPECT_TRUE(prefab.persistent[0].path.empty());
            EXPECT_EQ(
                world::make_object_id(region.persistent[0].id.uuid(), prefab.persistent[1].path),
                region.persistent[1].id
            );
            EXPECT_FALSE(EntityReader(prefab.entities).get<world::PersistentObject>(0).id);
        }

        TEST_F(SceneCompilerTest, RoamingObjectsBecomeSpawnRecords) {
            ASSERT_EQ(
                add_prefab(1, R"(  nodes:
    - { id: 1, persistent: Roaming, components: { wmoge.scene_test.Light: {} } }
    - { id: 2, parent: 1, persistent: Fixed }
)"),
                ""
            );
            ASSERT_EQ(add_prefab(2, "  nodes: [ { id: 1 } ]\n"), "");
            ASSERT_EQ(
                add_region(
                    3,
                    R"(  nodes:
    - { id: 10, prefab: )"
                        + id_text(1) + R"(, transform: { translation: [1, 2, 3] } }
    - { id: 11, prefab: )"
                        + id_text(1)
                        + R"(, overrides: [ { node: [1], component: wmoge.scene_test.Light, set: { range: 1 } } ] }
    - { id: 12, prefab: )"
                        + id_text(2) + R"(, persistent: Roaming }
    - { id: 13, prefab: )"
                        + id_text(1) + R"(, persistent: Fixed }
)"
                ),
                ""
            );
            world::RegionSource region;
            ASSERT_EQ(compile(3, region), "");
            EXPECT_EQ(EntityReader(region.entities).get_count(), 2u);
            ASSERT_EQ(region.roaming.size(), 3u);
            const u64 path[] = {10};
            EXPECT_EQ(region.roaming[0].id, world::make_object_id(make_id(3).uuid(), path));
            EXPECT_EQ(region.roaming[0].prefab.uuid(), make_id(1).uuid());
            EXPECT_EQ(region.roaming[0].transform.translation, Vec3(1, 2, 3));

            // Objects that differ from their prefab get an own one. So do those that only the instance marks.
            EXPECT_EQ(region.roaming[1].prefab.uuid(), make_instance_id(make_id(3), 11).uuid());
            EXPECT_EQ(region.roaming[2].prefab.uuid(), make_instance_id(make_id(3), 12).uuid());
            const CompilerDesc desc{m_components, m_find_file};
            const auto         instances = find_changed_instances(desc, get_file(3));
            ASSERT_EQ(instances.size(), 2u);
            world::PrefabSource prefab;
            Diagnostics         diagnostics;
            ASSERT_TRUE(compile_instance(desc, get_file(3), *instances[0], prefab, diagnostics));
            EXPECT_EQ(EntityReader(prefab.entities).get<Light>(0).range, 1.0f);
            ASSERT_EQ(prefab.persistent.size(), 2u);
            EXPECT_EQ(prefab.persistent[1].path, std::vector<u64>{2});
            ASSERT_TRUE(compile_instance(desc, get_file(3), *instances[1], prefab, diagnostics));
            EXPECT_EQ(prefab.persistent.size(), 1u);

            ASSERT_EQ(
                add_region(
                    3,
                    R"(  nodes:
    - { id: 1, persistent: Roaming }
    - { id: 2, prefab: )"
                        + id_text(1) + R"( }
    - { id: 3, parent: 2 }
    - { id: 4, components: { wmoge.scene_test.Door: { panel: 2 } } }
)"
                ),
                ""
            );
            expect_contains(
                compile(3, region),
                {"file_3:6: error: nodes[0]: a roaming object must be an instance of a prefab",
                 "file_3:8: error: nodes[2]: a roaming object can contain only the nodes of its prefab",
                 "file_3:9: error: nodes[3]: wmoge.scene_test.Door.panel: the target can leave this file"}
            );
            ASSERT_EQ(add_region(3, "  nodes: [ { id: 1 }, { id: 2, parent: 1, prefab: " + id_text(1) + " } ]\n"), "");
            expect_contains(compile(3, region), {"nodes[1].persistent: the object [2] is part of another one"});
        }

        TEST_F(SceneCompilerTest, ScenesCheckObjectFields) {
            ASSERT_EQ(add_prefab(1, "  nodes: [ { id: 1, persistent: Roaming } ]\n"), "");
            ASSERT_EQ(
                add_region(
                    2,
                    R"(  bounds: [ { min: [0, 0, 0], max: [1, 1, 1] } ]
  nodes:
    - { id: 1, persistent: Fixed }
    - { id: 2, components: { wmoge.scene_test.Trigger: { target: )"
                        + object_text(5, {10}) + R"( } } }
    - { id: 3, prefab: )"
                        + id_text(1) + " }\n"
                ),
                ""
            );
            const auto make_scene = [&](const std::string& target) {
                return "  regions: [ { name: lobby, file: " + id_text(2) + ", load: Start } ]\n  nodes:\n"
                       + "    - { id: 1, components: { wmoge.scene_test.Trigger: { target: " + target
                       + " } } }\n  on_demand:\n    - { id: 10, prefab: " + id_text(1) + " }\n";
            };
            for (const std::string& target : {object_text(2, {1}), object_text(2, {3}), object_text(5, {10})}) {
                ASSERT_EQ(add(SceneFileKind::Scene, 5, make_scene(target)), "");
                world::SceneSource scene;
                ASSERT_EQ(compile(5, scene), "");
                ASSERT_EQ(scene.regions.size(), 1u);
                EXPECT_EQ(scene.regions[0].name, "lobby");
                EXPECT_TRUE(scene.regions[0].load_at_start);
                ASSERT_EQ(scene.regions[0].bounds.size(), 1u);
                ASSERT_EQ(scene.on_demand.size(), 1u);
                EXPECT_EQ(scene.on_demand[0].prefab.uuid(), make_id(1).uuid());
                EXPECT_EQ(EntityReader(scene.entities).get_count(), 1u);
            }

            ASSERT_EQ(add(SceneFileKind::Scene, 5, make_scene(object_text(2, {2}))), "");
            world::SceneSource scene;
            expect_contains(
                compile(5, scene),
                {"file_5:7: error: nodes[0]: wmoge.scene_test.Trigger.target: the target is not a persistent object"}
            );
            ASSERT_EQ(add(SceneFileKind::Scene, 5, "  regions: [ { name: lobby, file: " + id_text(2) + " } ]\n"), "");
            expect_contains(compile(5, scene), {"regions[0]: in file_2:8: nodes[1]: wmoge.scene_test.Trigger.target:"});
        }

        TEST_F(SceneCompilerTest, ListsAssetsOnce) {
            const std::string a = id_text(20);
            const std::string b = id_text(21);
            ASSERT_EQ(
                add_region(
                    1,
                    R"(  nodes:
    - { id: 1, components: { wmoge.scene_test.Mesh: { mesh: )"
                        + b + ", variants: [ " + a + R"(, null ] } } }
    - { id: 2, components: { wmoge.scene_test.Mesh: { variants: [ null, )"
                        + a + R"( ] } } }
)"
                ),
                ""
            );
            world::RegionSource region;
            ASSERT_EQ(compile(1, region), "");
            ASSERT_EQ(region.entities.assets.size(), 2u);
            const auto get_asset = [&](const schema::AssetRef<Model>& reference) {
                const u64 index = reference.handle().hash();
                return index ? region.entities.assets.at(index - 1).id : Uuid();
            };
            const EntityReader reader(region.entities);
            EXPECT_EQ(get_asset(reader.get<Mesh>(0).mesh), make_id(21).uuid());
            EXPECT_EQ(get_asset(reader.get<Mesh>(0).variants[0]), make_id(20).uuid());
            EXPECT_EQ(get_asset(reader.get<Mesh>(0).variants[1]), Uuid());
            EXPECT_EQ(get_asset(reader.get<Mesh>(1).variants[1]), make_id(20).uuid());
        }

    } // namespace

} // namespace wmoge::scene_test
