// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/format.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/platform/crash_handler.hpp>
#include <wmoge/platform/platform_services.hpp>
#include <wmoge/platform/window_system.hpp>

#include <cstdio>

namespace {

    using namespace wmoge;

    class ConsoleSink final : public LogSink {
    public:
        void write(const LogMessage& message) noexcept override {
            std::printf("[log] %.*s\n", static_cast<int>(message.text.size()), message.text.data());
        }
    };

    void print_event(const platform::Event& event) {
        char             buffer[1280];
        const StringView name = platform::to_string(event.type);
        StringView       text = name;
        switch (event.type) {
            using enum platform::EventType;
            case WindowResized:
            case WindowFramebufferResized:
                text = format_to(buffer, "{} {}x{}", name, event.size.width, event.size.height);
                break;
            case WindowScaleChanged:
                text = format_to(buffer, "{} {}", name, event.scale);
                break;
            case KeyPressed:
            case KeyRepeated:
            case KeyReleased:
                text = format_to(buffer, "{} {}", name, platform::to_string(event.key.key));
                break;
            case TextEntered:
                text = format_to(buffer, "{} U+{:04X}", name, static_cast<u32>(event.text));
                break;
            case MouseMoved:
            case MouseRawMoved:
                text = format_to(buffer, "{} by {} {}", name, event.motion.delta_x, event.motion.delta_y);
                break;
            case MouseButtonPressed:
            case MouseButtonReleased:
                text = format_to(buffer, "{} {}", name, platform::to_string(event.mouse_button.button));
                break;
            case MouseWheel:
                text = format_to(buffer, "{} {} {}", name, event.wheel.x, event.wheel.y);
                break;
            case GamepadConnected:
            case GamepadDisconnected:
                text = format_to(buffer, "{} {}", name, event.gamepad);
                break;
            case GamepadButtonChanged:
                text = format_to(
                    buffer,
                    "{} {} {}",
                    name,
                    platform::to_string(event.gamepad_button.button),
                    event.gamepad_button.is_pressed
                );
                break;
            case GamepadAxisChanged:
                text = format_to(
                    buffer,
                    "{} {} {}",
                    name,
                    platform::to_string(event.gamepad_axis.axis),
                    event.gamepad_axis.value
                );
                break;
            case FileDropped:
                text = format_to(buffer, "{} {}", name, event.path);
                break;
            default:
                break;
        }

        const auto window = static_cast<unsigned long long>(event.window.hash() & 0xFFFF'FFFFu);
        std::printf("window %llu: %.*s\n", window, static_cast<int>(text.size()), text.data());
    }

    Status run(platform::WindowSystem& window_system) {
        for (const StringView title : {"WMOGE first window", "WMOGE second window", "WMOGE third window"}) {
            const auto window = window_system.create_window({.title = title, .size = {640, 360}});
            if (!window) {
                return window.status();
            }
        }

        u32 open_windows = 3;
        while (open_windows != 0) {
            for (const platform::Event& event : window_system.wait_events(std::chrono::milliseconds(10))) {
                print_event(event);
                if (event.type == platform::EventType::WindowCloseRequested) {
                    window_system.destroy_window(event.window);
                    --open_windows;
                }
            }

            std::fflush(stdout);
            log::flush();
        }

        return StatusCode::Ok;
    }

    Status run_application(Allocator& allocator, MemoryDomainId window_domain) {
        di::ServiceRegistry registry(allocator);
        WG_TRY(registry.initialize({}));
        platform::register_window_system(registry, {.memory_domain = window_domain});
        registry.require<platform::WindowSystem>();

        di::ServiceContainer container(allocator);
        WG_TRY(container.construct(registry));
        di::ServiceLifecycle lifecycle(allocator);
        WG_TRY(lifecycle.initialize(registry, container));
        return run(container.get<platform::WindowSystem>());
    }

} // namespace

/** Opens three windows and prints their events until all are closed. */
int main() {
    platform::install_crash_handler();

    const auto window_domain = memory::register_domain({.name = "windows"});
    if (!window_domain) {
        return 1;
    }

    SystemAllocator allocator;
    ConsoleSink     sink;
    if (!log::initialize({.allocator = allocator, .sink = sink})) {
        return 1;
    }

    const Status status = run_application(allocator, window_domain.value());
    log::shutdown();
    return status ? 0 : 1;
}
