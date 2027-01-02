// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/plugin/plugin_manager.hpp>

#include "log_internal.hpp"
#include "plugin_resolver_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/platform/dynamic_library.hpp>

#include <utility>

namespace wmoge::plugin {

    namespace {

        [[nodiscard]] StringView to_view(const char* text) noexcept {
            return text ? StringView(text) : StringView("none");
        }

        /** @brief Load the library of a plugin and keep it until the process exits, even if it has no entry point. */
        [[nodiscard]] Result<PluginEntry> load_entry(const AvailablePlugin& plugin) noexcept {
            if (plugin.entry) {
                return plugin.entry;
            }

            auto loaded = platform::DynamicLibrary::load(plugin.path);
            WG_TRY(loaded.status());
            platform::DynamicLibrary library = std::move(loaded).value();
            FixedString<128>         symbol(StringView("wmoge_plugin_"));
            symbol.append(plugin.name);
            const auto entry = reinterpret_cast<PluginEntry>(library.find_symbol(symbol.c_str()));
            library.keep_loaded();
            if (!entry) {
                WG_LOG_ERROR(LOG_PLUGIN, "'{}' does not export '{}'", plugin.path, symbol);
                return StatusCode::InvalidArgument;
            }

            return entry;
        }

        /** @brief Compare the layout version before any other field, because another layout moves them. */
        [[nodiscard]] Status check_desc(const AvailablePlugin& plugin, const PluginDesc* desc) noexcept {
            if (!desc) {
                WG_LOG_ERROR(LOG_PLUGIN, "Plugin '{}' has no descriptor", plugin.name);
                return StatusCode::InvalidArgument;
            }

            if (desc->layout_version != PLUGIN_LAYOUT_VERSION) {
                WG_LOG_ERROR(
                    LOG_PLUGIN,
                    "Plugin '{}' has layout version {}, expected {}",
                    plugin.name,
                    desc->layout_version,
                    PLUGIN_LAYOUT_VERSION
                );
                return StatusCode::VersionMismatch;
            }

            if (to_view(desc->build_id) != WG_BUILD_ID) {
                WG_LOG_ERROR(
                    LOG_PLUGIN,
                    "Plugin '{}' was built with '{}', expected '{}'",
                    plugin.name,
                    to_view(desc->build_id),
                    WG_BUILD_ID
                );
                return StatusCode::VersionMismatch;
            }

            if (to_view(desc->name) != plugin.name) {
                WG_LOG_ERROR(LOG_PLUGIN, "Plugin '{}' calls itself '{}'", plugin.name, to_view(desc->name));
                return StatusCode::InvalidArgument;
            }

            return StatusCode::Ok;
        }

        [[nodiscard]] Result<const PluginDesc*> load_plugin(const AvailablePlugin& plugin) noexcept {
            const auto entry = load_entry(plugin);
            WG_TRY(entry.status());
            const PluginDesc* const desc = entry.value()();
            WG_TRY(check_desc(plugin, desc));
            return desc;
        }

    } // namespace

    Status PluginManager::load(const PluginLoadDesc& desc) noexcept {
        WG_VERIFY(!std::exchange(m_loaded, true), "Plugins can be loaded only once");
        PluginResolver resolver(m_allocator, desc);
        WG_TRY(resolver.resolve());
        WG_TRY(m_plugins.try_reserve(resolver.order().size(), WG_ALLOC_META("plugins")));
        for (const u32 index : resolver.order()) {
            const AvailablePlugin& plugin = desc.available[index];
            const auto             loaded = load_plugin(plugin);
            if (!loaded) {
                WG_LOG_ERROR(
                    LOG_PLUGIN,
                    "Loading plugin '{}' from '{}' failed: {}, {}",
                    plugin.name,
                    plugin.entry ? StringView("the executable") : plugin.path,
                    loaded.status(),
                    resolver.describe(index)
                );
                m_plugins.clear();
                return loaded.status();
            }

            m_plugins.push_back(loaded.value());
            WG_LOG_INFO(LOG_PLUGIN, "Loaded plugin '{}'", plugin.name);
        }

        return StatusCode::Ok;
    }

    Status PluginManager::register_types(PluginContext& context) const noexcept {
        for (const PluginDesc* const plugin : m_plugins) {
            const Status status = plugin->register_types ? plugin->register_types(context) : Status{};
            if (status.is_error()) {
                WG_LOG_ERROR(LOG_PLUGIN, "Plugin '{}' cannot register its types: {}", to_view(plugin->name), status);
                return status;
            }
        }

        return StatusCode::Ok;
    }

    Status PluginManager::register_services(PluginContext& context) const noexcept {
        for (const PluginDesc* const plugin : m_plugins) {
            const Status status = plugin->register_services ? plugin->register_services(context) : Status{};
            if (status.is_error()) {
                WG_LOG_ERROR(LOG_PLUGIN, "Plugin '{}' cannot register its services: {}", to_view(plugin->name), status);
                return status;
            }
        }

        return StatusCode::Ok;
    }

} // namespace wmoge::plugin
