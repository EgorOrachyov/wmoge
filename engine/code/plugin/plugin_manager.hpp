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

#pragma once

#include "core/flat_map.hpp"
#include "core/flat_set.hpp"
#include "core/string_id.hpp"
#include "plugin/plugin.hpp"
#include "plugin/plugin_config.hpp"

#include <memory>
#include <vector>

namespace wmoge {

    class IocContainer;
    class FileSystem;

    /** @brief State of the plugin in system */
    enum class PluginState {
        None = 0,
        Loaded,
        Setup,
        Inited,
        Shutdown
    };

    /**
     * @class PluginInfo
     * @brief Info stored about plugin at runtime
     */
    struct PluginInfo {
        PluginPtr    plugin;
        PluginConfig config;
        PluginDecl   decl;
        PluginState  state;
    };

    /**
     * @class PluginManager
     * @brief Manager for engine plug-ins system
    */
    class PluginManager {
    public:
        PluginManager() = default;

        void load(FileSystem* fs);
        void setup(IocContainer* ioc);
        void init(Strid type);
        void shutdown();
        void add(const PluginDecl& plugin);
        void add(const std::vector<PluginDecl>& plugins);

    private:
        std::vector<PluginInfo> m_plugins;
    };

}// namespace wmoge