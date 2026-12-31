// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/schema/schema.hpp>

namespace wmoge::config {

    class SettingsStore;
    struct Line;

    /** @brief Largest settings file in bytes. Larger ones are ignored. */
    inline constexpr usize MAX_SETTINGS_FILE_SIZE = 1024 * 1024;

    /** @brief Sources of values in the order in which they must be applied. */
    enum class Layer : u8 {
        Game,        ///< May set all fields.
        Player,      ///< May set only `user` fields.
        CommandLine, ///< May set all fields, but only `user` fields in Shipping.
    };

    /**
     * @brief Values of all registered settings types, created with their defaults.
     *
     * A bad line is logged with its source and keeps the value of the earlier layer. Nothing is allocated after
     * initialization.
     *
     * @par Thread safety
     * Load on one thread during startup. Afterwards use only the main thread. Services keep their own copies.
     */
    class Settings {
    public:
        explicit Settings(Allocator& allocator) noexcept
            : m_allocator(allocator) {}
        ~Settings() { m_allocator.deallocate(m_storage); }

        Settings(const Settings&)            = delete;
        Settings& operator=(const Settings&) = delete;

        /** @brief Create the values of all settings types of a complete registry, which outlives this object. */
        [[nodiscard]] WG_ENGINE_API Status initialize(const schema::TypeRegistry& types) noexcept;

        /** @brief Apply lines such as `render.vsync = true`. The source names the file in log messages. */
        WG_ENGINE_API void apply(Layer layer, StringView text, StringView source) noexcept;

        /** @brief Apply the argument after each `--set` as one line. Other arguments are ignored. */
        WG_ENGINE_API void apply_command_line(Span<const StringView> arguments) noexcept;

        /** @brief Return the current values of a registered type. Asking for another type is fatal. */
        template<typename T>
        [[nodiscard]] const T& get() const noexcept {
            return *static_cast<const T*>(get(schema::type_of<T>()));
        }

    private:
        friend class SettingsStore;

        /** @brief Copies of the values kept for each type. */
        enum class Copy : u8 {
            Game,    ///< Defaults and game layer.
            Player,  ///< Game copy with the options of the player, which is what a file stores.
            Current, ///< Player copy with the command line, which is what services receive.
        };

        static constexpr usize COPY_COUNT = 3;

        struct Section {
            const schema::Type* type;
            usize               offset; ///< Position of the values in each copy.
        };

        [[nodiscard]] WG_ENGINE_API const void* get(const schema::Type& type) const noexcept;

        /** @brief Take over changed `user` fields as options of the player, or change nothing. */
        [[nodiscard]] Status change(const schema::Type& type, const void* values) noexcept;

        /** @brief Return the largest size of the text written by `format_player_options`. */
        [[nodiscard]] usize get_max_player_text_size() const noexcept;

        /** @brief Write all options of the player that differ from the game's value. */
        [[nodiscard]] StringView format_player_options(Span<char> destination) const noexcept;

        void apply_line(Layer layer, const Line& line, StringView source) noexcept;
        [[nodiscard]] Span<const Section> sections() const noexcept;
        [[nodiscard]] const Section* find_section(StringView name) const noexcept;
        [[nodiscard]] byte* get_values(const Section& section, Copy copy) const noexcept;

    private:
        Allocator& m_allocator;
        byte*      m_storage       = nullptr; ///< Sections followed by all copies.
        byte*      m_values        = nullptr;
        usize      m_section_count = 0;
        usize      m_copy_size     = 0;
        Layer      m_layer         = Layer::Game; ///< Latest applied layer.
    };

} // namespace wmoge::config
