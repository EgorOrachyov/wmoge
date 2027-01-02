// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/app/project.hpp>

#include "log_internal.hpp"

#include <wmoge/app/project_desc.generated.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/serialization/cooked_file.hpp>

namespace wmoge::app {

    namespace {

        [[nodiscard]] StringView to_view(const schema::CookedString& text) noexcept {
            const Span<const char> characters = text.view();
            return {characters.data(), characters.size()};
        }

        [[nodiscard]] Result<Span<byte>> read_file(io::FileSystem& files, StringView path, Span<byte> memory) noexcept {
            const Result<io::FileHandle> file = files.open(path);
            WG_TRY(file.status());
            const u64 size   = files.get_size(file.value());
            Status    status = StatusCode::OutOfCapacity;
            if (size <= memory.size()) {
                memory = memory.first(static_cast<usize>(size));
                status = files.read(file.value(), 0, memory);
            }

            files.close(file.value());
            WG_TRY(status);
            return memory;
        }

    } // namespace

    CookedProjectLoader::CookedProjectLoader(Span<const plugin::AvailablePlugin> available) noexcept
        : m_available(available) {}

    CookedProjectLoader::~CookedProjectLoader() = default;

    Result<ProjectInfo> CookedProjectLoader::load(io::FileSystem& files) {
        static_assert(ALIGNMENT == serialization::COOKED_FILE_ALIGNMENT);
        const usize              offset = (ALIGNMENT - reinterpret_cast<uptr>(m_memory) % ALIGNMENT) % ALIGNMENT;
        const Result<Span<byte>> file   = read_file(files, PATH, Span<byte>(m_memory).subspan(offset, MAX_FILE_SIZE));
        if (!file) {
            WG_LOG_ERROR(LOG_APP, "Cannot read the project '{}': {}", PATH, file.status());
            return file.status();
        }

        const Result<Span<byte>> block = serialization::open_cooked_file(file.value());
        WG_TRY(block.status());
        const Result<const ProjectDesc*> desc = schema::open_block<ProjectDesc>(block.value());
        WG_TRY(desc.status());

        const Span<const schema::CookedString> plugins = desc.value()->plugins.view();
        if (plugins.size() > MAX_PLUGINS) {
            WG_LOG_ERROR(LOG_APP, "The project selects {} plugins, but the limit is {}", plugins.size(), MAX_PLUGINS);
            return StatusCode::OutOfCapacity;
        }

        m_plugins.clear();
        for (const schema::CookedString& name : plugins) {
            m_plugins.push_back(to_view(name));
        }

        const Span<const schema::CookedString> renderers = desc.value()->renderers.view();
        if (renderers.size() > MAX_RENDERERS) {
            WG_LOG_ERROR(
                LOG_APP,
                "The project names {} renderers, but the limit is {}",
                renderers.size(),
                MAX_RENDERERS
            );
            return StatusCode::OutOfCapacity;
        }

        m_renderers.clear();
        for (const schema::CookedString& name : renderers) {
            m_renderers.push_back(to_view(name));
        }

        return ProjectInfo{
            .name      = to_view(desc.value()->name),
            .plugins   = m_plugins.as_span(),
            .renderers = m_renderers.as_span(),
            .available = m_available,
        };
    }

} // namespace wmoge::app
