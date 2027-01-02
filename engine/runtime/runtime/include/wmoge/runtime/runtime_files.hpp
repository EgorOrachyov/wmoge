// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/world_definition.hpp>
#include <wmoge/jobs/job_graph.hpp>

namespace wmoge {

    class Allocator;

    namespace io {
        class FileSystem;
    } // namespace io

} // namespace wmoge

namespace wmoge::runtime {

    /** @brief Files that a program needs. */
    struct RuntimeFileNames {
        StringView             frame = "frame/frame.yaml"; ///< Relative to the project or the engine.
        Span<const StringView> worlds;                     ///< Kinds of worlds, such as `game`.
    };

    /** @brief Contents of these files. All groups are replaced by their systems. Views borrow the loader. */
    struct RuntimeFiles {
        jobs::JobGraphDesc                   frame;
        Span<const ecs::WorldDefinitionDesc> worlds;             ///< Valid ones in the order of the request.
        bool                                 has_errors = false; ///< Some files are missing or wrong, which was logged.
    };

    /** @brief Reads the frame and the system lists of worlds. The executable chooses the implementation. */
    class RuntimeLoader {
    public:
        virtual ~RuntimeLoader() = default;

        /** @brief Read all files and log all problems. Later calls replace the result. */
        [[nodiscard]] virtual Result<RuntimeFiles>
        load(io::FileSystem& files, Allocator& allocator, const RuntimeFileNames& names) = 0;

        /** @brief Free the result. */
        virtual void release() = 0;
    };

    /** @brief Reads the cooked files of a project, which needs no YAML parser. */
    class CookedRuntimeLoader final : public RuntimeLoader {
    public:
        static constexpr StringView PATH = "project:/runtime.wgcooked";

        // Defined in the library, which does not export the virtual table.
        WG_ENGINE_API CookedRuntimeLoader() noexcept;
        WG_ENGINE_API ~CookedRuntimeLoader() override;

        CookedRuntimeLoader(const CookedRuntimeLoader&)            = delete;
        CookedRuntimeLoader& operator=(const CookedRuntimeLoader&) = delete;

        [[nodiscard]] WG_ENGINE_API Result<RuntimeFiles>
        load(io::FileSystem& files, Allocator& allocator, const RuntimeFileNames& names) override;
        WG_ENGINE_API void release() override;

    private:
        struct State;

        [[nodiscard]] Status read(io::FileSystem& files, const RuntimeFileNames& names, RuntimeFiles& out_files);

    private:
        State* m_state = nullptr;
    };

} // namespace wmoge::runtime
