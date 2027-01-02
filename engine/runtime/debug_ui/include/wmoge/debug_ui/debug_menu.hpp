// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/containers/array.hpp>
    #include <wmoge/core/export.hpp>
    #include <wmoge/core/fixed_string.hpp>
    #include <wmoge/core/span.hpp>
    #include <wmoge/core/status.hpp>
    #include <wmoge/core/string_view.hpp>
    #include <wmoge/core/types.hpp>
    #include <wmoge/debug_ui/debug_panel.hpp>
    #include <wmoge/platform/event.hpp>

namespace wmoge::debug_ui {

    /** @brief Rectangle or letter, as the shader `debug_ui` reads it. */
    struct DebugQuad {
        u32 position = 0; ///< x and y in pixels, 16 bits each.
        u32 size     = 0; ///< Width and height, 16 bits each.
        u32 color    = 0; ///< sRGB with alpha, 8 bits each, red in the lowest bits.
        u32 glyph    = 0; ///< Character code. Zero fills the rectangle.
    };

    struct DebugMenuDesc {
        u32 max_quads  = 16'384;
        u32 max_panels = 256;
    };

    /**
     * @brief Text menu inside the running game, used with a keyboard or a gamepad.
     *
     * Services add panels, which run only while they are visible. Pass all events to `process` before the UI of the game,
     * and call `update` once at the start of a frame. Nothing is allocated after initialization.
     *
     * @par Thread safety
     * Use only the main thread.
     */
    class DebugMenu {
    public:
        static constexpr usize MAX_NAME_SIZE = 63;

        explicit DebugMenu(Allocator& allocator) noexcept
            : m_panels(allocator),
              m_quads(allocator),
              m_changed(allocator),
              m_inputs(allocator) {}

        DebugMenu(const DebugMenu&)            = delete;
        DebugMenu& operator=(const DebugMenu&) = delete;

        WG_ENGINE_API Status initialize(const DebugMenuDesc& desc = {}) noexcept;

        /** @brief All owners must have removed their panels. */
        WG_ENGINE_API void shutdown() noexcept;

        /**
         * @brief Add a panel drawn by `owner.draw_debug_panel(DebugPanel&)`. Slashes in the name create submenus.
         * Return InvalidArgument for a malformed or used name and OutOfCapacity if there are too many panels.
         */
        template<typename T>
        Status add_panel(StringView name, T& owner) noexcept {
            return add_panel(name, &owner, [](void* data, DebugPanel& panel) noexcept {
                static_cast<T*>(data)->draw_debug_panel(panel);
            });
        }

        /** @brief Remove all panels of an owner. Call before it is destroyed. */
        template<typename T>
        void remove_panels(T& owner) noexcept {
            remove_owner(&owner);
        }

        /** @brief State the size of the image in pixels and the scale of the display. */
        WG_ENGINE_API void set_viewport(u32 width, u32 height, f32 scale = 1.0f) noexcept;

        /** @brief Take one event. Return true if the game must not react to it. */
        WG_ENGINE_API bool process(const platform::Event& event) noexcept;

        /** @brief Whether the last event gave control to the menu. The program then releases all actions of the game. */
        [[nodiscard]] bool has_taken_control() const noexcept { return m_has_taken_control; }

        /** @brief Whether keys, mouse and gamepads go to the menu. */
        [[nodiscard]] bool has_control() const noexcept { return m_state == State::Control; }
        [[nodiscard]] bool is_open() const noexcept { return m_state != State::Closed; }

        /** @brief Run the visible panels, which may change values, and collect what to draw. */
        WG_ENGINE_API void update(f32 real_delta_time) noexcept;

        /** @brief Return the quads of the last update in the order of drawing. Empty if nothing is visible. */
        [[nodiscard]] Span<const DebugQuad> get_quads() const noexcept { return m_quads.as_span(); }

        /** @brief Write a comment line with the new and old value of each changed tweakable. */
        [[nodiscard]] WG_ENGINE_API StringView format_changed_tweakables(Span<char> destination) const noexcept;

    private:
        friend class DebugPanel;

        using Name = FixedString<MAX_NAME_SIZE>;
        using Draw = void (*)(void* owner, DebugPanel& panel) noexcept;

        enum class State : u8 {
            Closed,
            Control, ///< Open and receives the input.
            Watch,   ///< Open while the game receives the input.
        };

        struct Panel {
            Name  name;
            void* owner     = nullptr;
            Draw  draw      = nullptr;
            bool  is_pinned = false;
        };

        struct Input {
            DebugCommand command = DebugCommand::None;
            bool         is_fast = false;
            char         text    = '\0';
        };

        WG_ENGINE_API Status add_panel(StringView name, void* owner, Draw draw) noexcept;
        WG_ENGINE_API void remove_owner(const void* owner) noexcept;
        [[nodiscard]] Panel* find_panel(StringView name) noexcept;

        bool process_key(const platform::KeyEvent& key, bool is_repeated) noexcept;
        void process_gamepad(platform::GamepadButton button, bool is_pressed) noexcept;
        void press(DebugCommand command, bool is_fast = false, char text = '\0') noexcept;
        void switch_menu() noexcept;
        void set_state(State state) noexcept;
        void reset_held() noexcept;

        void repeat_held(f32 delta_time) noexcept;
        [[nodiscard]] Input take_input() noexcept;
        void move(bool is_next) noexcept;
        void go_back() noexcept;
        void open(StringView path) noexcept;

        /** @brief Call `function(StringView path, bool is_submenu)` for every line of the open submenu. */
        template<typename Function>
        void for_each_entry(Function&& function) const noexcept;

        void draw_menu(const Input& input) noexcept;
        void draw_list(DebugPanel& panel) noexcept;
        void draw_pinned() noexcept;
        void update_scroll(const DebugPanel& panel, u32 line_count) noexcept;
        void fill_line(u32 x, u32 y, u32 color) noexcept;
        void draw_text(u32 x, u32 y, StringView text, u32 color, u32 max_columns) noexcept;
        void add_quad(const DebugQuad& quad) noexcept;
        void remember_change(TweakableBase& tweakable) noexcept;

    private:
        Array<Panel>          m_panels; ///< Sorted by name.
        Array<DebugQuad>      m_quads;
        Array<TweakableBase*> m_changed; ///< Tweakables that a panel has changed.
        Array<Input>          m_inputs;  ///< Waiting for the next updates.
        u32                   m_max_panels = 0;
        u32                   m_max_quads  = 0;
        u32                   m_width      = 1280;
        u32                   m_height     = 720;
        u32                   m_scale      = 1;

        State m_state             = State::Closed;
        bool  m_has_taken_control = false;
        bool  m_is_updating       = false;
        bool  m_is_cut            = false; ///< The last update needed more quads.

        Name m_path;                  ///< Open panel or submenu. Empty for the main menu.
        u32  m_selected      = 0;     ///< Control of the open page.
        u32  m_control_count = 0;     ///< Controls of the open page in the last update.
        u32  m_first_line    = 0;     ///< Scroll position.
        bool m_is_following  = false; ///< Scroll to the selected control.

        FixedString<31> m_edit; ///< Number that is being typed.
        bool            m_is_editing = false;

        bool         m_is_back_held = false; ///< Gamepad.
        bool         m_is_fast_held = false;
        DebugCommand m_held         = DebugCommand::None; ///< Direction repeated while the D-pad is held.
        f32          m_repeat_time  = 0.0f;               ///< Seconds until the next repetition.
    };

} // namespace wmoge::debug_ui

#endif
