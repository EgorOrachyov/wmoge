// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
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
     * Frame jobs may read live fields, which change only between frames or at the start of one.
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

#if WG_ENABLE_NON_RETAIL
        // Fields for the debug UI. Sections are numbered in the order of the registry.

        [[nodiscard]] usize get_section_count() const noexcept { return m_section_count; }
        [[nodiscard]] WG_ENGINE_API const schema::SettingsTable& get_section(usize index) const noexcept;

        /** @brief Return the current value, stored as the type of the field. */
        [[nodiscard]] WG_ENGINE_API const void* get_value(usize section, const schema::Setting& field) const noexcept;

        /** @brief Write the current value as text. `get_max_text_size` tells the largest size. */
        [[nodiscard]] WG_ENGINE_API StringView
        format_value(usize section, const schema::Setting& field, Span<char> destination) const noexcept;

        /** @brief Read both limits of a live number into variables of its type. */
        WG_ENGINE_API static void
        get_limits(const schema::Setting& field, void* out_minimum, void* out_maximum) noexcept;

        /**
         * @brief Change a `live` field between frames or in `begin_frame`. It is not saved as an option of the player.
         * Return InvalidArgument for other fields and invalid text.
         */
        WG_ENGINE_API Status change_live(usize section, const schema::Setting& field, StringView text) noexcept;

        /** @brief Write all values changed by `change_live` as lines of `game.cfg`. */
        [[nodiscard]] WG_ENGINE_API StringView format_live_changes(Span<char> destination) const noexcept;

        /** @brief Return the largest size of the text of all live fields. */
        [[nodiscard]] WG_ENGINE_API usize get_max_live_text_size() const noexcept;
#endif

    private:
        friend class SettingsStore;

        /** @brief Copies of the values kept for each type. */
        enum class Copy : u8 {
            Game,    ///< Defaults and game layer.
            Player,  ///< Game copy with the options of the player, which is what a file stores.
            Current, ///< Player copy with the command line, which is what services receive.
            Start,   ///< Current copy without changes of the debug UI. Missing in Shipping.
        };

        static constexpr usize COPY_COUNT = WG_ENABLE_NON_RETAIL ? 4 : 3;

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

        /** @brief Write the selected fields whose values differ between two copies. */
        template<typename Filter>
        [[nodiscard]] StringView
        format_changes(Copy from, Copy to, Filter&& filter, Span<char> destination) const noexcept;

        /** @brief Return the largest size of the lines of all selected fields. */
        template<typename Filter>
        [[nodiscard]] usize get_max_size(Filter&& filter) const noexcept;

        /** @brief Remember the current value as not changed by the debug UI. */
        void keep_start_value(const Section& section, const schema::Setting& field) noexcept;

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
