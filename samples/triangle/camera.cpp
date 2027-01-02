// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "camera.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/math/affine.hpp>
#include <wmoge/math/projection.hpp>
#include <wmoge/math/quat.hpp>
#include <wmoge/triangle/triangle_settings.generated.hpp>

#include <algorithm>

namespace wmoge {

    namespace {

        using input::ActionKind;
        using input::Control;
        using input::ControlType;
        using input::DeviceKind;
        using input::Direction;
        using platform::Key;

        enum Action : u32 {
            Move,
            Look,
            Rise,
            Sprint,
            Exit,
        };

        constexpr input::ActionDesc ACTIONS[] = {
            {.name = "move", .kind = ActionKind::Axis2D},
            {.name = "look", .kind = ActionKind::Look},
            {.name = "rise", .kind = ActionKind::Axis},
            {.name = "sprint"},
            {.name = "exit"},
        };

        constexpr input::ActionSetDesc SETS[] = {
            {.name = "camera", .cursor = platform::CursorMode::Captured, .actions = ACTIONS},
        };

        constexpr input::LayoutBindingDesc
        bind(Action action, Control control, Direction direction = Direction::None, f32 scale = 1.0f) {
            return {.action = action, .slot = {.binding = {control, {}}, .direction = direction, .scale = scale}};
        }

        constexpr input::LayoutBindingDesc KEYBOARD[] = {
            bind(Move, Control::key(Key::W), Direction::Up),
            bind(Move, Control::key(Key::S), Direction::Down),
            bind(Move, Control::key(Key::A), Direction::Left),
            bind(Move, Control::key(Key::D), Direction::Right),
            bind(Look, {ControlType::MouseMotion, 0}),
            bind(Rise, Control::key(Key::E), Direction::Up),
            bind(Rise, Control::key(Key::Q), Direction::Down),
            bind(Sprint, Control::key(Key::LeftShift)),
            bind(Exit, Control::key(Key::Escape)),
        };

        constexpr input::LayoutBindingDesc GAMEPAD[] = {
            bind(Move, {ControlType::GamepadStick, 0}),
            bind(Look, {ControlType::GamepadStick, 1}),
            bind(Rise, {ControlType::GamepadTrigger, 1}),
            bind(Rise, {ControlType::GamepadTrigger, 0}, Direction::None, -1.0f),
            bind(Sprint, Control::gamepad_button(platform::GamepadButton::LeftStick)),
            bind(Exit, Control::gamepad_button(platform::GamepadButton::Start)),
        };

        constexpr input::LayoutDesc LAYOUTS[] = {
            {.name = "keyboard_default", .device = DeviceKind::KeyboardMouse, .bindings = KEYBOARD},
            {.name = "gamepad_default", .device = DeviceKind::Gamepad, .bindings = GAMEPAD},
        };

        /** @brief Supplies the actions from code, because the sample has no project. */
        class CameraInputLoader final : public input::InputLoader {
        public:
            Result<input::InputFiles> load(io::FileSystem&, Allocator&) override {
                return input::InputFiles{.sets = SETS, .layouts = LAYOUTS};
            }

            void release() override {}
        };

    } // namespace

    Camera::Camera(Allocator& allocator) noexcept
        : m_settings(allocator),
          m_io(m_files),
          m_input(allocator, m_files, m_io, m_settings) {}

    Camera::~Camera() {
        m_input.shutdown();
        m_io.shutdown();
        m_files.shutdown();
    }

    Status Camera::initialize(const platform::WindowSystem& window_system) noexcept {
        WG_TRY(schema::register_input(m_types));
        WG_TRY(schema::register_triangle(m_types));
        m_types.freeze();
        WG_TRY(m_settings.initialize(m_types));
        WG_TRY(m_files.initialize({.max_files = 1}));

        CameraInputLoader loader;
        WG_TRY(m_input.initialize({.loader = &loader, .window_system = &window_system, .player_file = {}}));
        m_input.push_set("camera"_sid);
        return StatusCode::Ok;
    }

    void Camera::update(platform::Duration elapsed) noexcept {
        m_input.update(elapsed, platform::Clock::now());

        const Vec2 look = m_input.get_look("camera.look"_sid);
        m_yaw -= look.x;
        m_pitch = std::clamp(m_pitch + look.y, -1.5f, 1.5f);

        const f32  speed     = m_input.is_active("camera.sprint"_sid) ? 6.0f : 2.0f;
        const f32  distance  = speed * static_cast<f32>(platform::to_seconds(elapsed));
        const Vec2 move      = m_input.get_axis2d("camera.move"_sid);
        const Vec3 direction = {move.x, m_input.get_axis("camera.rise"_sid), -move.y};
        m_position           = m_position + math::rotate(get_rotation(), direction) * distance;
    }

    bool Camera::wants_to_exit() const noexcept {
        return m_input.is_pressed("camera.exit"_sid);
    }

    Mat4 Camera::get_clip_from_world(f32 aspect_ratio, f32 field_of_view) const noexcept {
        const Affine3 world_from_view(math::to_mat3(get_rotation()), m_position);
        return math::perspective_infinite(field_of_view, aspect_ratio, 0.05f) * math::inverse_rigid(world_from_view);
    }

    Quat Camera::get_rotation() const noexcept {
        return math::from_axis_angle({0.0f, 1.0f, 0.0f}, m_yaw) * math::from_axis_angle({1.0f, 0.0f, 0.0f}, m_pitch);
    }

} // namespace wmoge
