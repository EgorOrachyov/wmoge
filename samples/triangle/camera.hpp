// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/config/settings.hpp>
#include <wmoge/input/input_system.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/math/mat.hpp>
#include <wmoge/math/quat.hpp>
#include <wmoge/math/vec.hpp>
#include <wmoge/platform/window_system.hpp>
#include <wmoge/schema/schema.hpp>

namespace wmoge {

    /** @brief Free camera. The same code serves keyboard, mouse and gamepads. */
    class Camera {
    public:
        explicit Camera(Allocator& allocator) noexcept;
        ~Camera();

        Status initialize(const platform::WindowSystem& window_system) noexcept;

        void process(const platform::Event& event, bool is_consumed) noexcept { m_input.process(event, is_consumed); }
        void release_input() noexcept { m_input.release_all(); }
        void update(platform::Duration elapsed) noexcept;

        [[nodiscard]] config::Settings& get_settings() noexcept { return m_settings; }
        [[nodiscard]] platform::CursorMode get_cursor_mode() const noexcept { return m_input.get_cursor_mode(); }
        [[nodiscard]] bool wants_to_exit() const noexcept;
        [[nodiscard]] Mat4 get_clip_from_world(f32 aspect_ratio, f32 field_of_view) const noexcept;

    private:
        [[nodiscard]] Quat get_rotation() const noexcept;

    private:
        const schema::Type*  m_type_storage[32] = {};
        schema::TypeRegistry m_types{m_type_storage};
        config::Settings     m_settings;
        io::FileSystem       m_files;
        io::AsyncIo          m_io;
        input::InputSystem   m_input;

        Vec3 m_position = {0.0f, 0.0f, 2.0f};
        f32  m_yaw      = 0.0f; ///< Left is positive.
        f32  m_pitch    = 0.0f; ///< Up is positive.
    };

} // namespace wmoge
