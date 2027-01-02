// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/mesh_tools/mesh_compiler.hpp>
#include <wmoge/render/mesh_data.hpp>

#include <gtest/gtest.h>
#include <mikktspace.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace wmoge::mesh_tools::test {
    namespace {

        using render::GeometryLayout;
        using render::GeometryStream;
        using render::VertexFormat;

        // Square of two by two meters that faces +Z, with its texture upright.
        constexpr StringView SQUARE = "o wall\n"
                                      "v -1 0 0\nv 1 0 0\nv 1 2 0\nv -1 2 0\n"
                                      "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
                                      "vn 0 0 1\n"
                                      "f 1/1/1 2/2/1 3/3/1\nf 1/1/1 3/3/1 4/4/1\n";

        [[nodiscard]] bool read(MeshFile& file, StringView text, std::string& out_error, StringView extension = "obj") {
            return file.read(std::as_bytes(Span<const char>(text.data(), text.size())), extension, out_error);
        }

        [[nodiscard]] CompiledMesh
        compile(StringView text, StringView name, const MeshImport& settings = {}, StringView extension = "obj") {
            MeshFile     file;
            CompiledMesh mesh;
            std::string  error;
            EXPECT_TRUE(read(file, text, error, extension)) << error;
            EXPECT_TRUE(file.compile(name, settings, mesh, error)) << error;
            return mesh;
        }

        template<typename T>
        [[nodiscard]] T load(const CompiledMesh& mesh, GeometryStream stream, usize index, usize stride) {
            const render::MeshLodSource& lod = mesh.desc.lods.back();
            const GeometryLayout         layout =
                render::get_geometry_layout(mesh.desc.format, lod.vertex_count, lod.index_count);
            T value;
            std::memcpy(
                &value,
                mesh.parts[0].data() + layout.offsets[static_cast<usize>(stream)] + index * stride,
                sizeof(T)
            );
            return value;
        }

        /** @brief Return the normal that the order of the corners of a triangle gives. */
        [[nodiscard]] Vec3 get_face_normal(const CompiledMesh& mesh, u32 triangle) {
            Vec3 corners[3];
            for (u32 i = 0; i < 3; ++i) {
                const u32 index = load<u32>(mesh, GeometryStream::Indices, triangle * 3 + i, 4);
                corners[i]      = load<Vec3>(mesh, GeometryStream::Positions, index, sizeof(Vec3));
            }

            return math::normalize(math::cross(corners[1] - corners[0], corners[2] - corners[0]));
        }

        [[nodiscard]] Vec3 unpack_normal(u32 value) {
            const auto get_part = [](u32 bits) {
                return static_cast<f32>(static_cast<i16>(bits & 0xFFFFu)) / 32767.0f;
            };
            const f32 x    = get_part(value);
            const f32 y    = get_part(value >> 16);
            const f32 z    = 1.0f - std::abs(x) - std::abs(y);
            const f32 fold = std::max(-z, 0.0f);
            return math::normalize(Vec3(x + (x >= 0.0f ? -fold : fold), y + (y >= 0.0f ? -fold : fold), z));
        }

        /** @brief Triangle corners of a compiled mesh, with V up as the reference expects it. */
        struct Corners {
            explicit Corners(const CompiledMesh& mesh) {
                for (u32 i = 0; i < mesh.desc.lods.back().index_count; ++i) {
                    const u32  index  = load<u32>(mesh, GeometryStream::Indices, i, 4);
                    const auto vertex = load<render::PackedVertex>(mesh, GeometryStream::Attributes, index, 16);
                    positions.push_back(load<Vec3>(mesh, GeometryStream::Positions, index, sizeof(Vec3)));
                    normals.push_back(unpack_normal(vertex.normal));
                    tangents.push_back(unpack_normal(vertex.tangent & ~1u));
                    signs.push_back((vertex.tangent & 1u) != 0 ? -1.0f : 1.0f);
                    uvs.push_back({vertex.uv.x, 1.0f - vertex.uv.y});
                }
            }

            std::vector<Vec3> positions;
            std::vector<Vec3> normals;
            std::vector<Vec3> tangents;
            std::vector<f32>  signs;
            std::vector<Vec2> uvs;
        };

        /** @brief Compare the tangents of a mesh with those that the library returns for its final triangles. */
        void expect_reference_tangents(const CompiledMesh& mesh) {
            Corners               corners(mesh);
            static constexpr auto GET = [](const SMikkTSpaceContext* context) -> const Corners& {
                return *static_cast<const Corners*>(context->m_pUserData);
            };
            static constexpr auto COPY = [](const Vec3& value, float* out_value) {
                out_value[0] = value.x;
                out_value[1] = value.y;
                out_value[2] = value.z;
            };
            SMikkTSpaceInterface functions{};
            functions.m_getNumFaces = [](const SMikkTSpaceContext* context) {
                return static_cast<int>(GET(context).positions.size() / 3);
            };
            functions.m_getNumVerticesOfFace = [](const SMikkTSpaceContext*, int) { return 3; };
            functions.m_getPosition = [](const SMikkTSpaceContext* context, float* out_value, int face, int corner) {
                COPY(GET(context).positions[static_cast<usize>(face * 3 + corner)], out_value);
            };
            functions.m_getNormal = [](const SMikkTSpaceContext* context, float* out_value, int face, int corner) {
                COPY(GET(context).normals[static_cast<usize>(face * 3 + corner)], out_value);
            };
            functions.m_getTexCoord = [](const SMikkTSpaceContext* context, float* out_value, int face, int corner) {
                const Vec2& uv = GET(context).uvs[static_cast<usize>(face * 3 + corner)];
                out_value[0]   = uv.x;
                out_value[1]   = uv.y;
            };
            functions.m_setTSpaceBasic =
                [](const SMikkTSpaceContext* context, const float* tangent, float sign, int face, int corner) {
                    const usize i = static_cast<usize>(face * 3 + corner);
                    const Vec3  expected(tangent[0], tangent[1], tangent[2]);
                    EXPECT_GT(math::dot(GET(context).tangents[i], expected), 0.9999f) << i;
                    EXPECT_EQ(GET(context).signs[i], sign) << i;
                };
            const SMikkTSpaceContext context{.m_pInterface = &functions, .m_pUserData = &corners};
            EXPECT_NE(genTangSpaceDefault(&context), 0);
        }

        /** @brief Return a glTF file with one triangle that faces +Z and the given attributes, nodes and meshes. */
        [[nodiscard]] std::string make_gltf(const std::string& attributes, const std::string& nodes) {
            // Three positions, then four floats for each of the corners, then three indices.
            const std::string data = "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA"
                                     "AACAPwAAAAAAAAAAAACAPwAAgD8AAAAAAAAAAAAAgD8AAIA/AAAAAAAAAAAAAIA/"
                                     "AAABAAIA";
            return R"({"asset":{"version":"2.0"},"scene":0,"buffers":[{"byteLength":90,)"
                   R"("uri":"data:application/octet-stream;base64,)"
                   + data + R"("}],"bufferViews":[{"buffer":0,"byteLength":36},)"
                   + R"({"buffer":0,"byteOffset":36,"byteLength":48},{"buffer":0,"byteOffset":84,"byteLength":6},)"
                   + R"({"buffer":0,"byteOffset":44,"byteLength":36,"byteStride":12}],)"
                   + R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3",)"
                   + R"("min":[0,0,0],"max":[1,1,0]},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC4"},)"
                   + R"({"bufferView":2,"componentType":5123,"count":3,"type":"SCALAR"},)"
                   + R"({"bufferView":1,"byteOffset":4,"componentType":5126,"count":3,"type":"VEC3"},)"
                   + R"({"bufferView":3,"componentType":5126,"count":3,"type":"VEC2"}],)"
                   + R"("materials":[{"name":"stone"}],"meshes":[{"name":"m","primitives":[{"material":0,"indices":2,)"
                   + R"("attributes":{"POSITION":0)" + attributes + "}}]}]," + nodes + "}";
        }

        TEST(MeshToolsTest, ConvertsAxesAndDensity) {
            const CompiledMesh mesh = compile(SQUARE, "wall");
            ASSERT_EQ(mesh.parts.size(), 1u);
            EXPECT_EQ(mesh.desc.format, VertexFormat::Static);
            EXPECT_TRUE(mesh.warnings.empty());
            ASSERT_EQ(mesh.desc.lods.size(), 1u);
            EXPECT_EQ(mesh.desc.lods[0].vertex_count, 4u);
            EXPECT_EQ(mesh.desc.lods[0].index_count, 6u);
            ASSERT_EQ(mesh.desc.lods[0].submeshes.size(), 1u);
            EXPECT_NEAR(mesh.desc.lods[0].submeshes[0].uv_density, 0.5f, 1e-5f);
            EXPECT_NEAR(mesh.desc.bounds.min.x, -1.0f, 1e-5f);
            EXPECT_NEAR(mesh.desc.bounds.max.y, 2.0f, 1e-5f);

            // The model looks toward +Z in the file and toward -Z in the engine.
            EXPECT_NEAR(get_face_normal(mesh, 0).z, -1.0f, 1e-5f);
            EXPECT_NEAR(get_face_normal(mesh, 1).z, -1.0f, 1e-5f);
            for (u32 i = 0; i < 4; ++i) {
                const Vec3 position = load<Vec3>(mesh, GeometryStream::Positions, i, sizeof(Vec3));
                const auto vertex   = load<render::PackedVertex>(mesh, GeometryStream::Attributes, i, 16);
                EXPECT_EQ(vertex.normal, render::pack_normal({0.0f, 0.0f, -1.0f}));
                EXPECT_EQ(vertex.tangent & 1u, 0u); // Green points up, as the texture does.
                EXPECT_NEAR(vertex.uv.y, 1.0f - position.y * 0.5f, 1e-5f);
                EXPECT_NEAR(vertex.uv.x, 0.5f - position.x * 0.5f, 1e-5f);
            }
        }

        TEST(MeshToolsTest, SplitsTangentsAtBordersOfUvs) {
            // Three squares in a row with one normal. The second one continues the texture, the third one mirrors it.
            constexpr StringView ROW =
                "o row\nv 0 0 0\nv 1 0 0\nv 2 0 0\nv 3 0 0\nv 0 1 0\nv 1 1 0\nv 2 1 0\nv 3 1 0\n"
                "vt 0 0\nvt 0.3 0\nvt 0.6 0\nvt 0 0.3\nvt 0.3 0.3\nvt 0.6 0.3\nvn 0 0 1\n"
                "f 1/1/1 2/2/1 6/5/1 5/4/1\nf 2/2/1 3/3/1 7/6/1 6/5/1\nf 3/3/1 4/2/1 8/5/1 7/6/1\n";
            const CompiledMesh mesh = compile(ROW, "row");
            EXPECT_EQ(mesh.desc.lods[0].vertex_count, 10u); // The two vertices before the mirrored square are double.
            expect_reference_tangents(mesh);
        }

        TEST(MeshToolsTest, MatchesReferenceTangents) {
            // A curved grid whose UVs are turned and bent, with a border in the middle and a mirrored half.
            constexpr int SIZE = 8;
            std::string   text = "o grid\n";
            const auto    add  = [&](const char* name, f32 x, f32 y, f32 z) {
                text += std::string(name) + " " + std::to_string(x) + " " + std::to_string(y) + " " + std::to_string(z)
                        + "\n";
            };
            for (int y = 0; y <= SIZE; ++y) {
                for (int x = 0; x <= SIZE; ++x) {
                    const f32 u = static_cast<f32>(x) / SIZE - 0.5f;
                    const f32 v = static_cast<f32>(y) / SIZE - 0.5f;
                    add("v", u, v, u * u - v * v * v);
                    const Vec3 normal = math::normalize(Vec3(-2.0f * u, 3.0f * v * v, 1.0f));
                    add("vn", normal.x, normal.y, normal.z);
                    add("vt", 0.8f * u + 0.3f * v * v, 0.9f * v - 0.2f * u, 0.0f);
                    add("vt", 0.3f - 0.5f * u, v + 0.4f * u, 0.0f);
                }
            }

            for (int y = 0; y < SIZE; ++y) {
                for (int x = 0; x < SIZE; ++x) {
                    text += "f";
                    for (const auto& [dx, dy] : {std::pair(0, 0), std::pair(1, 0), std::pair(1, 1), std::pair(0, 1)}) {
                        const int index = (y + dy) * (SIZE + 1) + x + dx + 1;
                        const int uv    = index * 2 - (x < SIZE / 2 ? 1 : 0);
                        text += " " + std::to_string(index) + "/" + std::to_string(uv) + "/" + std::to_string(index);
                    }

                    text += "\n";
                }
            }

            const CompiledMesh mesh = compile(text, "grid");
            EXPECT_EQ(mesh.desc.lods[0].vertex_count, 90u);
            expect_reference_tangents(mesh);
        }

        TEST(MeshToolsTest, KeepsTangentsOfTheFile) {
            // The first corner has the normal Z and the tangent X, but UVs that are turned. The front axis turns X around.
            const std::string nodes      = R"("nodes":[{"name":"gem","mesh":0}],"scenes":[{"nodes":[0]}])";
            const std::string attributes = R"(,"NORMAL":3,"TEXCOORD_0":4)";
            for (const bool has_tangents : {false, true}) {
                const std::string gltf = make_gltf(attributes + (has_tangents ? R"(,"TANGENT":1)" : ""), nodes);
                const Corners     corners(compile(gltf, "gem", {}, "gltf"));
                const Vec3        expected = has_tangents ? Vec3(-1.0f, 0.0f, 0.0f) : Vec3(0.7071f, 0.7071f, 0.0f);
                for (usize i = 0; i < corners.positions.size(); ++i) {
                    if (corners.normals[i].z < -0.9f) {
                        EXPECT_GT(math::dot(corners.tangents[i], expected), 0.999f) << i;
                    }
                }
            }
        }

        TEST(MeshToolsTest, AppliesSettings) {
            const CompiledMesh mesh = compile(SQUARE, "wall", {.scale = 2.0f, .front = FrontAxis::NegativeZ});
            EXPECT_NEAR(mesh.desc.bounds.max.y, 4.0f, 1e-5f);
            EXPECT_NEAR(mesh.desc.lods[0].submeshes[0].uv_density, 0.25f, 1e-5f);
            EXPECT_NEAR(get_face_normal(mesh, 0).z, 1.0f, 1e-5f);

            // A model that looks toward +X in the file is turned to -Z.
            constexpr StringView SIDE = "o side\nv 0 0 0\nv 0 0 -1\nv 0 1 0\nf 1 2 3\n";
            EXPECT_NEAR(get_face_normal(compile(SIDE, "side", {.front = FrontAxis::PositiveX}), 0).z, -1.0f, 1e-5f);
            EXPECT_NEAR(get_face_normal(compile(SIDE, "side", {.front = FrontAxis::NegativeX}), 0).z, 1.0f, 1e-5f);
        }

        TEST(MeshToolsTest, CollectsLodsFromNames) {
            const std::string text = std::string(SQUARE).replace(0, 7, "o wall_LOD0\n")
                                     + "o wall_LOD1\nf 1/1/1 2/2/1 3/3/1\no box\nf 1/1/1 2/2/1 4/4/1\n";
            MeshFile          file;
            std::string       error;
            ASSERT_TRUE(read(file, text, error)) << error;
            EXPECT_EQ(file.get_names(), (std::vector<std::string>{"wall", "box"}));

            CompiledMesh mesh;
            ASSERT_TRUE(file.compile("wall", {.lod_reduction = 0.3f}, mesh, error)) << error;
            ASSERT_EQ(mesh.desc.lods.size(), 2u);
            EXPECT_EQ(mesh.desc.lods[0].index_count, 6u);
            EXPECT_EQ(mesh.desc.lods[1].index_count, 3u);
            EXPECT_NEAR(mesh.desc.lods[1].screen_size, 0.3f, 1e-5f);

            // The base part is the coarsest LOD.
            ASSERT_EQ(mesh.parts.size(), 2u);
            EXPECT_EQ(mesh.parts[0].size(), render::get_geometry_layout(mesh.desc.format, 3, 3).size);
            EXPECT_EQ(mesh.parts[1].size(), render::get_geometry_layout(mesh.desc.format, 4, 6).size);
        }

        TEST(MeshToolsTest, KeepsColorsUnlessTold) {
            const std::string gltf =
                make_gltf(R"(,"COLOR_0":1)", R"("nodes":[{"name":"gem","mesh":0}],"scenes":[{"nodes":[0]}])");
            const CompiledMesh kept = compile(gltf, "gem", {}, "gltf");
            EXPECT_EQ(kept.desc.format, VertexFormat::StaticColorUv2);
            EXPECT_TRUE(kept.warnings.empty());
            ASSERT_EQ(kept.desc.slots, (std::vector<std::string>{"stone"}));
            EXPECT_GE(kept.parts[0].size(), 3 * (sizeof(Vec3) + 28) + 3 * sizeof(u32));

            const CompiledMesh dropped = compile(gltf, "gem", {.vertex_data = VertexData::Static}, "gltf");
            EXPECT_EQ(dropped.desc.format, VertexFormat::Static);
            ASSERT_EQ(dropped.warnings.size(), 1u);
            EXPECT_NE(dropped.warnings[0].find("colors"), std::string::npos);
        }

        TEST(MeshToolsTest, KeepsFacesOfMirroredObjects) {
            const std::string nodes = R"("nodes":[{"name":"left","mesh":0},)"
                                      R"({"name":"right","mesh":0,"scale":[-1,1,1],"translation":[5,0,0]}],)"
                                      R"("scenes":[{"nodes":[0,1]}])";
            const std::string gltf  = make_gltf("", nodes);
            EXPECT_NEAR(get_face_normal(compile(gltf, "left", {}, "gltf"), 0).z, -1.0f, 1e-5f);

            const CompiledMesh mirrored = compile(gltf, "right", {}, "gltf");
            EXPECT_NEAR(get_face_normal(mirrored, 0).z, -1.0f, 1e-5f);
            EXPECT_NEAR(mirrored.desc.bounds.min.x, -5.0f, 1e-5f);

            const CompiledMesh moved = compile(gltf, "right", {.object_pivot = true}, "gltf");
            EXPECT_NEAR(moved.desc.bounds.min.x, 0.0f, 1e-5f);
            EXPECT_NEAR(moved.desc.bounds.max.x, 1.0f, 1e-5f);
        }

        TEST(MeshToolsTest, SplitsMaterialsIntoSlots) {
            const std::string  text = "o box\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\n"
                                      "usemtl wood\nf 1 2 3\nusemtl iron\nf 2 4 3\nusemtl wood\nf 1 4 3\n";
            const CompiledMesh mesh = compile(text, "box");
            ASSERT_EQ(mesh.desc.slots, (std::vector<std::string>{"wood", "iron"}));
            ASSERT_EQ(mesh.desc.lods[0].submeshes.size(), 2u);
            EXPECT_EQ(mesh.desc.lods[0].submeshes[0].index_count, 6u);
            EXPECT_EQ(mesh.desc.lods[0].submeshes[1].first_index, 6u);
            EXPECT_EQ(mesh.desc.lods[0].submeshes[1].slot, 1u);
            EXPECT_EQ(mesh.desc.lods[0].submeshes[0].uv_density, 0.0f);
        }

        TEST(MeshToolsTest, RejectsDamagedFiles) {
            const std::string gltf     = make_gltf("", R"("nodes":[{"name":"gem","mesh":0}],"scenes":[{"nodes":[0]}])");
            const std::string external = R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":9,"uri":"a.bin"}]})";
            const std::pair<std::string, StringView> files[] = {
                {"", "obj"},
                {"v 0 0 0\n", "obj"},
                {gltf.substr(0, gltf.size() / 2), "gltf"},
                {external, "gltf"},
                {"glTF is not followed by a header", "glb"},
                {"Kaydara FBX Binary  ", "fbx"},
                {"no mesh at all", "fbx"},
            };
            for (const auto& [text, extension] : files) {
                MeshFile    file;
                std::string error;
                EXPECT_FALSE(read(file, text, error, extension)) << text;
                EXPECT_FALSE(error.empty()) << text;
            }

            MeshFile     file;
            CompiledMesh mesh;
            std::string  error;
            ASSERT_TRUE(read(file, SQUARE, error));
            EXPECT_FALSE(file.compile("door", {}, mesh, error));
            EXPECT_NE(error.find("door"), std::string::npos);
        }

        TEST(MeshToolsTest, GivesEqualResults) {
            const CompiledMesh a = compile(SQUARE, "wall");
            const CompiledMesh b = compile(SQUARE, "wall");
            EXPECT_EQ(a.parts, b.parts);
        }

    } // namespace
} // namespace wmoge::mesh_tools::test
