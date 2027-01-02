// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/mesh_tools/mesh_import.generated.hpp>
#include <wmoge/render/mesh_source.generated.hpp>

#include <memory>
#include <string>
#include <vector>

namespace wmoge::mesh_tools {

    namespace detail {
        struct SourceScene;
    } // namespace detail

    /** @brief Mesh in the form in which the engine loads it. */
    struct CompiledMesh {
        render::MeshSource             desc{};
        std::vector<std::vector<byte>> parts{};    ///< The coarsest LOD, then finer ones.
        std::vector<std::string>       warnings{}; ///< Data of the source that the mesh does not contain.
    };

    /** @brief Objects of one source file. */
    class MeshFile {
    public:
        MeshFile();
        ~MeshFile();

        MeshFile(const MeshFile&)            = delete;
        MeshFile& operator=(const MeshFile&) = delete;

        /** @brief Return whether `read` knows this file extension, given in lowercase. */
        [[nodiscard]] static bool is_mesh_extension(StringView extension);

        /** @brief Read a glTF, FBX or OBJ file. Files that it refers to are not read. */
        [[nodiscard]] bool read(Span<const byte> file, StringView extension, std::string& out_error);

        /** @brief Return the names of all objects. Objects such as `rock_LOD0` and `rock_LOD1` form one, `rock`. */
        [[nodiscard]] std::vector<std::string> get_names() const;

        /** @brief Convert one object. Equal inputs give equal results. */
        [[nodiscard]] bool
        compile(StringView name, const MeshImport& settings, CompiledMesh& out_mesh, std::string& out_error) const;

    private:
        std::unique_ptr<detail::SourceScene> m_scene;
    };

} // namespace wmoge::mesh_tools
