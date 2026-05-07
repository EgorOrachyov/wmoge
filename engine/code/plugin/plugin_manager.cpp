/**********************************************************************************/
/* Wmoge game engine                                                              */
/* Available at github https://github.com/EgorOrachyov/wmoge                      */
/**********************************************************************************/
/* MIT License                                                                    */
/*                                                                                */
/* Copyright (c) 2023 Egor Orachyov                                               */
/*                                                                                */
/* Permission is hereby granted, free of charge, to any person obtaining a copy   */
/* of this software and associated documentation files (the "Software"), to deal  */
/* in the Software without restriction, including without limitation the rights   */
/* to use, copy, modify, merge, publish, distribute, sublicense, and/or sell      */
/* copies of the Software, and to permit persons to whom the Software is          */
/* furnished to do so, subject to the following conditions:                       */
/*                                                                                */
/* The above copyright notice and this permission notice shall be included in all */
/* copies or substantial portions of the Software.                                */
/*                                                                                */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR     */
/* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,       */
/* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE    */
/* AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER         */
/* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,  */
/* OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE  */
/* SOFTWARE.                                                                      */
/**********************************************************************************/

#include "plugin_manager.hpp"

#include "core/ioc_container.hpp"
#include "core/log.hpp"
#include "io/tree_yaml.hpp"

namespace wmoge {

    void PluginManager::load(FileSystem* fs) {
        for (auto& info : m_plugins) {
            if (info.state != PluginState::None) {
                continue;
            }

            IoContext         ctx;
            const std::string file_path = info.decl.path + "/plugin.yaml";

            const Status status = io_yaml_tree_read_desc(ctx, fs, file_path, info.config);
            if (!status) {
                WG_LOG_ERROR("failed to load plugin " << file_path);
                continue;
            }

            info.plugin = info.decl.factory();
            info.state  = PluginState::Loaded;
            WG_LOG_INFO("load plugin " << info.config.name);
        }
    }

    void PluginManager::setup(IocContainer* ioc) {
        int count = 0;
        for (auto& info : m_plugins) {
            if (info.state == PluginState::Loaded) {
                info.plugin->on_register(ioc);
                info.state = PluginState::Setup;
                count++;
            }
        }
        WG_LOG_INFO("register plugins (" << count << ")");
    }

    void PluginManager::init(Strid type) {
        int count = 0;
        for (auto& info : m_plugins) {
            if (info.state == PluginState::Setup && info.config.type == type) {
                info.plugin->on_init();
                info.state = PluginState::Inited;
                count++;
            }
        }
        WG_LOG_INFO("init plugins (" << count << ") of " << type);
    }

    void PluginManager::shutdown() {
        int count = 0;
        for (auto& info : m_plugins) {
            if (info.state == PluginState::Inited) {
                info.plugin->on_shutdown();
                info.state = PluginState::Shutdown;
                count++;
            }
        }
        WG_LOG_INFO("shutdown plugins (" << count << ")");
    }

    void PluginManager::add(const PluginDecl& plugin) {
        auto& info = m_plugins.emplace_back();
        info.decl  = plugin;
    }

    void PluginManager::add(const std::vector<PluginDecl>& plugins) {
        for (const auto& plugin : plugins) {
            add(plugin);
        }
    }

}// namespace wmoge