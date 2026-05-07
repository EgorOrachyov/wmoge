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

#include "app/app.hpp"
#include "app/engine_signals.hpp"
#include "plugin/plugin.hpp"

#include <optional>

namespace wmoge {

    /**
     * @class EngineWindowConfig
     * @brief Engine primary window config
    */
    struct EngineWindowConfig {
        std::string         title;
        int                 width  = 1280;
        int                 height = 720;
        std::optional<bool> maximized;
        std::optional<bool> iconified;
        std::optional<bool> decoration;
        std::optional<bool> fullscreen;
    };

    /**
     * @class EngineApplicationConfig
     * @brief Engine runtime config
    */
    struct EngineApplicationConfig {
        ApplicationConfig*      app_config = nullptr;
        EngineWindowConfig*     window     = nullptr;
        EngineSignals*          signals    = nullptr;
        std::vector<PluginDecl> plugins;
    };

    /**
     * @class EngineApplication
     * @brief Base class for application based on engine runtime
    */
    class EngineApplication : public Application {
    public:
        EngineApplication(EngineApplicationConfig& config);

        Status on_init() override;
        Status on_iteration() override;
        Status on_shutdown() override;
        bool   should_close() override;

    protected:
        EngineApplicationConfig& m_engine_config;
        class Engine*            m_engine = nullptr;
    };

}// namespace wmoge