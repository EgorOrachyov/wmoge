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

#include "edt_editor.hpp"

#include "app/engine.hpp"
#include "app/engine_signals.hpp"
#include "asset/asset_db.hpp"
#include "asset/asset_manager.hpp"
#include "core/ioc_container.hpp"
#include "plugin/plugin_manager.hpp"
#include "profiler/profiler_cpu.hpp"

#include "action/edt_action_manager.hpp"
#include "action/edt_actions.hpp"
#include "app/edt_cfg.hpp"
#include "app/edt_editor.hpp"
#include "control/edt_menu_manager.hpp"
#include "icon/edt_icon_manager.hpp"
#include "notifications/edt_notification_manager.hpp"
#include "panel/edt_panel_manager.hpp"
#include "panels/edt_panel_about.hpp"
#include "style/edt_style_manager.hpp"
#include "window/edt_main_window.hpp"

namespace wmoge {

    static void edt_editor_init_actions(EdtActionManager* manager, EdtActions* actions) {
        {
            EdtActionDesc desc;
            desc.name               = "editor.file.new_scene";
            desc.title              = "New Scene...";
            desc.help               = "Create new scene";
            desc.icon               = EdtIcon{};
            actions->file.new_scene = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name                = "editor.file.open_scene";
            desc.title               = "Open Scene...";
            desc.help                = "Open existing scene";
            desc.icon                = EdtIcon{};
            actions->file.open_scene = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name                 = "editor.file.new_project";
            desc.title                = "New Project...";
            desc.help                 = "Create new project";
            desc.icon                 = EdtIcon{};
            actions->file.new_project = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name                  = "editor.file.open_project";
            desc.title                 = "Open Project...";
            desc.help                  = "Open existing project";
            desc.icon                  = EdtIcon{};
            actions->file.open_project = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name                  = "editor.file.open_project";
            desc.title                 = "Open Project...";
            desc.help                  = "Open existing project";
            desc.icon                  = EdtIcon{};
            actions->file.open_project = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name              = "editor.file.settings";
            desc.title             = "Settings";
            desc.help              = "Open editor settings";
            desc.icon              = EdtIcon{"settings"};
            actions->file.settings = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name                = "editor.file.fullscreen";
            desc.title               = "Fullscreen";
            desc.help                = "Toggle on/off editor fullscreen mode";
            desc.icon                = EdtIcon{"fullscreen"};
            actions->file.fullscreen = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name          = "editor.file.exit";
            desc.title         = "Exit";
            desc.help          = "Exit editor application";
            desc.icon          = EdtIcon{"exit"};
            actions->file.exit = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name          = "editor.edit.undo";
            desc.title         = "Undo";
            desc.help          = "Undo last edit action";
            desc.icon          = EdtIcon{"undo"};
            actions->edit.undo = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name          = "editor.edit.redo";
            desc.title         = "Redo";
            desc.help          = "Redo next edit action";
            desc.icon          = EdtIcon{"redo"};
            actions->edit.redo = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name             = "editor.edit.history";
            desc.title            = "History...";
            desc.help             = "Show actions history";
            desc.icon             = EdtIcon{"undo_history"};
            actions->edit.history = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name            = "editor.edit.remove";
            desc.title           = "Remove";
            desc.help            = "Remove";
            desc.icon            = EdtIcon{"remove"};
            actions->edit.remove = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name            = "editor.edit.rename";
            desc.title           = "Rename";
            desc.help            = "Rename";
            desc.icon            = EdtIcon{"rename"};
            actions->edit.rename = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name               = "editor.edit.duplicate";
            desc.title              = "Duplicate";
            desc.help               = "Duplicate";
            desc.icon               = EdtIcon{"duplicate"};
            actions->edit.duplicate = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name         = "editor.edit.cut";
            desc.title        = "Cut";
            desc.help         = "Cut";
            desc.icon         = EdtIcon{"cut"};
            actions->edit.cut = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name          = "editor.edit.copy";
            desc.title         = "Copy";
            desc.help          = "Copy";
            desc.icon          = EdtIcon{"copy"};
            actions->edit.copy = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name           = "editor.edit.paste";
            desc.title          = "Paste";
            desc.help           = "Paste";
            desc.icon           = EdtIcon{"paste"};
            actions->edit.paste = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name           = "editor.help.about";
            desc.title          = "About";
            desc.help           = "Show general engine info";
            desc.icon           = EdtIcon{"about"};
            actions->help.about = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name             = "editor.help.license";
            desc.title            = "License";
            desc.help             = "Show license info";
            desc.icon             = EdtIcon{"license"};
            actions->help.license = manager->make_new(std::move(desc));
        }
        {
            EdtActionDesc desc;
            desc.name                   = "editor.help.documentation";
            desc.title                  = "Documenation";
            desc.help                   = "Show engine and editor documentation";
            desc.icon                   = EdtIcon{"docs"};
            actions->help.documentation = manager->make_new(std::move(desc));
        }
    }

    static void edt_editor_init_menus(EdtMenuBarManager* manager) {
        manager->add_menu("", "file", "File");
        {
            manager->add_section("file", "scene", "SCENE");
            manager->add_section("file", "project", "PROJECT");
            manager->add_section("file", "editor", "EDITOR");
            manager->add_section("file", "other", "OTHER");
        }

        manager->add_menu("", "edit", "Edit");
        {
            manager->add_section("edit", "history", "HISTORY");
            manager->add_section("edit", "modify", "MODIFY");
        }

        manager->add_menu("", "build", "Build");
        manager->add_menu("", "debug", "Debug");
        manager->add_menu("", "tools", "Tools");

        manager->add_menu("", "help", "Help");
        {
            manager->add_section("help", "engine", "ENGINE");
            manager->add_section("help", "other", "OTHER");
        }
    }

    static void edt_editor_register_actions_in_menu(EdtMenuBarManager* manager, EdtActions* actions) {
        manager->add_item("file:scene", actions->file.new_scene);
        manager->add_item("file:scene", actions->file.open_scene);
        manager->add_item("file:project", actions->file.new_project);
        manager->add_item("file:project", actions->file.open_project);
        manager->add_item("file:editor", actions->file.settings);
        manager->add_item("file:editor", actions->file.fullscreen);
        manager->add_item("file:other", actions->file.exit);

        manager->add_item("edit:history", actions->edit.undo);
        manager->add_item("edit:history", actions->edit.redo);
        manager->add_item("edit:history", actions->edit.history);
        manager->add_item("edit:modify", actions->edit.remove);
        manager->add_item("edit:modify", actions->edit.rename);
        manager->add_item("edit:modify", actions->edit.duplicate);
        manager->add_item("edit:modify", actions->edit.cut);
        manager->add_item("edit:modify", actions->edit.copy);
        manager->add_item("edit:modify", actions->edit.paste);

        manager->add_item("help:engine", actions->help.about);
        manager->add_item("help:engine", actions->help.license);
        manager->add_item("help:engine", actions->help.documentation);
    }

    static void edt_editor_register_common_panels(EdtPanelManager* manager) {
        manager->register_panel_type(make_ref<EdtPanelTypeAbout>());
    }

    static void edt_editor_bind_common_actions(EdtActions* actions, EdtMainWindow* main_window, EdtEditor* editor) {
        //actions->file.fullscreen->on_execute().bind([=](auto) {
        //    main_window->fullscreen();
        //});
        //actions->file.exit->on_execute().bind([=](auto) {
        //    editor->request_close();
        //});
    }

    EdtEditor::EdtEditor(IocContainer* ioc_container) {
        m_ioc_container = ioc_container;
    }

    Status EdtEditor::init() {
        WG_PROFILE_CPU_EDITOR("EdtEditor::init");

        m_engine           = m_ioc_container->resolve_value<Engine>();
        m_plugin_manager   = m_ioc_container->resolve_value<PluginManager>();
        m_action_manager   = m_ioc_container->resolve_value<EdtActionManager>();
        m_icon_manager     = m_ioc_container->resolve_value<EdtIconManager>();
        m_menu_bar_manager = m_ioc_container->resolve_value<EdtMenuBarManager>();
        m_panel_manager    = m_ioc_container->resolve_value<EdtPanelManager>();
        m_actions          = m_ioc_container->resolve_value<EdtActions>();
        m_config           = m_ioc_container->resolve_value<EdtCfg>();

        WG_CHECKED(m_engine->asset_db()->load_manifest(m_config->common.root_manifest));

        const std::string    icons_file  = m_config->common.default_icons;
        const Ref<IconAtlas> icons_atlas = m_engine->asset_manager()->load_wait(icons_file).cast<IconAtlas>();
        m_icon_manager->add_atlas(icons_file, icons_atlas);
        m_icon_manager->set_null(icons_atlas->try_find_icon("null").value_or(Icon{}));

        edt_editor_init_actions(m_action_manager, m_actions);
        edt_editor_init_menus(m_menu_bar_manager);
        edt_editor_register_actions_in_menu(m_menu_bar_manager, m_actions);
        edt_editor_register_common_panels(m_panel_manager);

        m_panel_manager->init_panel_types();
        m_panel_manager->load_markups(m_engine->asset_manager());
        m_panel_manager->bind_common_actions(m_actions);
        m_panel_manager->register_actions(m_action_manager);
        m_panel_manager->register_menus(m_menu_bar_manager);

        m_main_window = m_ioc_container->resolve_value<EdtMainWindow>();
        m_main_window->load_markup(m_engine->asset_manager());
        m_main_window->set_menu_title_padding(m_config->ui.menu_lable_padding);
        m_main_window->set_menu_icons_scale(m_config->ui.menu_icons_scale);
        m_main_window->show(m_engine->ui_manager());

        edt_editor_bind_common_actions(m_actions, m_main_window, this);

        m_plugin_manager->init(SID("editor"));

        m_engine->engine_signals()->end_frame.bind([=]() {
            m_main_window->process_pending_actions();
        });

        return WG_OK;
    }

    Status EdtEditor::shutdown() {
        WG_PROFILE_CPU_EDITOR("EdtEditor::shutdown");

        return WG_OK;
    }

    Status EdtEditor::update() {
        WG_PROFILE_CPU_EDITOR("EdtEditor::update");

        m_panel_manager->update();
        m_main_window->update();

        return WG_OK;
    }

    void EdtEditor::request_close() {
        m_engine->request_close();
    }

    bool EdtEditor::close_requested() const {
        return m_engine->close_requested();
    }

    Engine*            EdtEditor::engine() { return m_engine; }
    EdtActionManager*  EdtEditor::action_manager() { return m_action_manager; }
    EdtIconManager*    EdtEditor::icon_manager() { return m_icon_manager; }
    EdtMenuBarManager* EdtEditor::menu_bar_manager() { return m_menu_bar_manager; }
    EdtPanelManager*   EdtEditor::panel_manager() { return m_panel_manager; }
    EdtMainWindow*     EdtEditor::main_window() { return m_main_window; }
    EdtActions*        EdtEditor::actions() { return m_actions; }
    EdtCfg*            EdtEditor::config() { return m_config; }

}// namespace wmoge