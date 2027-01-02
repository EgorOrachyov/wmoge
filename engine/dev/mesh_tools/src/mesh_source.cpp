// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "mesh_source_internal.hpp"

#include <assimp/IOSystem.hpp>
#include <assimp/Importer.hpp>
#include <assimp/config.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <algorithm>
#include <cctype>
#include <map>

namespace wmoge::mesh_tools::detail {

    namespace {

        /** @brief Hides all files, because cooking would not notice changes of files that nobody declared. */
        class NoFiles final : public Assimp::IOSystem {
        public:
            bool Exists(const char*) const override { return false; }
            char getOsSeparator() const override { return '/'; }
            Assimp::IOStream* Open(const char*, const char*) override { return nullptr; }
            void Close(Assimp::IOStream*) override {}
        };

        [[nodiscard]] Vec3 to_vec3(const aiVector3D& value) {
            return {value.x, value.y, value.z};
        }

        [[nodiscard]] Affine3 to_affine(const aiMatrix4x4& m) {
            Affine3 result;
            result.rows[0] = {m.a1, m.a2, m.a3, m.a4};
            result.rows[1] = {m.b1, m.b2, m.b3, m.b4};
            result.rows[2] = {m.c1, m.c2, m.c3, m.c4};
            return result;
        }

        /** @brief Return the turn that brings the axes named by an FBX file to X, Y and Z. */
        [[nodiscard]] Affine3 get_axis_correction(const aiScene& scene) {
            constexpr const char* AXES[]  = {"CoordAxis", "UpAxis", "FrontAxis"};
            constexpr const char* SIGNS[] = {"CoordAxisSign", "UpAxisSign", "FrontAxisSign"};

            Affine3 result;
            if (scene.mMetaData == nullptr) {
                return result;
            }

            Vec4 rows[3];
            u32  used = 0;
            for (u32 i = 0; i < 3; ++i) {
                int32_t axis = 0;
                int32_t sign = 0;
                if (!scene.mMetaData->Get(AXES[i], axis) || !scene.mMetaData->Get(SIGNS[i], sign) || axis < 0
                    || axis > 2) {
                    return result;
                }

                f32 row[3]{};
                row[axis] = sign < 0 ? -1.0f : 1.0f;
                rows[i]   = {row[0], row[1], row[2], 0.0f};
                used |= 1u << axis;
            }

            if (used == 7) {
                std::ranges::copy(rows, result.rows);
            }

            return result;
        }

        void read_uvs(const aiMesh& mesh, u32 channel, std::vector<Vec2>& out_uvs) {
            if (mesh.HasTextureCoords(channel)) {
                out_uvs.reserve(mesh.mNumVertices);
                for (u32 i = 0; i < mesh.mNumVertices; ++i) {
                    out_uvs.push_back({mesh.mTextureCoords[channel][i].x, mesh.mTextureCoords[channel][i].y});
                }
            }
        }

        [[nodiscard]] SourceSurface read_surface(const aiScene& scene, const aiMesh& mesh) {
            SourceSurface surface;
            surface.has_skin = mesh.HasBones();
            if (mesh.mMaterialIndex < scene.mNumMaterials) {
                surface.material = scene.mMaterials[mesh.mMaterialIndex]->GetName().C_Str();
            }

            const auto copy = [&](const aiVector3D* values, std::vector<Vec3>& out_values) {
                if (values != nullptr) {
                    std::transform(values, values + mesh.mNumVertices, std::back_inserter(out_values), to_vec3);
                }
            };
            copy(mesh.mVertices, surface.positions);
            copy(mesh.mNormals, surface.normals);
            copy(mesh.mTangents, surface.tangents);
            copy(mesh.mBitangents, surface.bitangents);
            read_uvs(mesh, 0, surface.uvs);
            read_uvs(mesh, 1, surface.uvs2);
            if (mesh.HasVertexColors(0)) {
                for (u32 i = 0; i < mesh.mNumVertices; ++i) {
                    const aiColor4D& color = mesh.mColors[0][i];
                    surface.colors.push_back({color.r, color.g, color.b, color.a});
                }
            }

            for (u32 i = 0; i < mesh.mNumFaces; ++i) {
                const aiFace& face = mesh.mFaces[i];
                if (face.mNumIndices == 3) {
                    surface.indices.insert(surface.indices.end(), face.mIndices, face.mIndices + 3);
                }
            }

            if (surface.tangents.empty()) {
                calculate_tangents(surface);
            }

            return surface;
        }

        /** @brief Split a name such as `rock_LOD1`. Names without a number are level zero. */
        [[nodiscard]] std::pair<std::string, u32> split_name(const std::string& name) {
            constexpr StringView MARK = "_lod";

            usize digits = name.size();
            while (digits > 0 && std::isdigit(static_cast<unsigned char>(name[digits - 1]))) {
                --digits;
            }

            const usize count = name.size() - digits;
            if (count == 0 || count > 2 || digits <= MARK.size()) {
                return {name, 0};
            }

            const std::string mark     = name.substr(digits - MARK.size(), MARK.size());
            const bool        is_level = std::ranges::equal(mark, MARK, [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == b;
            });
            if (!is_level) {
                return {name, 0};
            }

            return {name.substr(0, digits - MARK.size()), static_cast<u32>(std::stoul(name.substr(digits)))};
        }

        void read_node(const aiNode& node, const Affine3& parent, SourceScene& out_scene) {
            const Affine3 transform = parent * to_affine(node.mTransformation);
            if (node.mNumMeshes > 0) {
                const auto [name, level] = split_name(node.mName.C_Str());
                const auto has_name = [&, &wanted = name](const SourceObject& object) { return object.name == wanted; };
                auto       object   = std::ranges::find_if(out_scene.objects, has_name);
                if (object == out_scene.objects.end()) {
                    object = out_scene.objects.insert(object, SourceObject{.name = name});
                }

                object->lods.push_back({
                    .level             = level,
                    .scene_from_object = transform,
                    .surfaces          = std::vector<u32>(node.mMeshes, node.mMeshes + node.mNumMeshes),
                });
            }

            for (u32 i = 0; i < node.mNumChildren; ++i) {
                read_node(*node.mChildren[i], transform, out_scene);
            }
        }

        /** @brief Sort the levels and give names to objects without one. */
        [[nodiscard]] bool finish_objects(SourceScene& scene, std::string& out_error) {
            u32 index = 0;
            for (SourceObject& object : scene.objects) {
                std::ranges::stable_sort(object.lods, {}, &SourceLod::level);
                const auto same = std::ranges::adjacent_find(object.lods, {}, &SourceLod::level);
                if (same != object.lods.end()) {
                    out_error = "several objects are named '" + object.name + "'";
                    return false;
                }

                if (object.name.empty()) {
                    object.name = "object_" + std::to_string(index);
                }

                ++index;
            }

            return true;
        }

    } // namespace

    bool read_scene(Span<const byte> file, StringView extension, SourceScene& out_scene, std::string& out_error) {
        constexpr u32 STEPS = aiProcess_Triangulate | aiProcess_SortByPType | aiProcess_GenSmoothNormals
                              | aiProcess_JoinIdenticalVertices | aiProcess_ImproveCacheLocality | aiProcess_GlobalScale
                              | aiProcess_ValidateDataStructure;

        Assimp::Importer importer;
        importer.SetIOHandler(new NoFiles); // The importer deletes it.
        importer.SetPropertyInteger(AI_CONFIG_PP_SBP_REMOVE, aiPrimitiveType_POINT | aiPrimitiveType_LINE);
        importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
        importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_READ_ANIMATIONS, false);

        const std::string    hint(extension);
        const aiScene* const scene = importer.ReadFileFromMemory(file.data(), file.size(), STEPS, hint.c_str());
        if (scene == nullptr || scene->mRootNode == nullptr) {
            out_error = importer.GetErrorString();
            if (out_error.empty()) {
                out_error = "the file is damaged";
            }

            if (extension == "gltf") {
                out_error += " (only .gltf files that contain all their data can be read, otherwise use .glb)";
            }

            return false;
        }

        out_scene = {};
        for (u32 i = 0; i < scene->mNumMeshes; ++i) {
            out_scene.surfaces.push_back(read_surface(*scene, *scene->mMeshes[i]));
        }

        read_node(*scene->mRootNode, get_axis_correction(*scene), out_scene);
        if (out_scene.objects.empty()) {
            out_error = "the file contains no triangles";
            return false;
        }

        return finish_objects(out_scene, out_error);
    }

} // namespace wmoge::mesh_tools::detail
