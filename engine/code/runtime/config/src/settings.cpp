// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/config/settings.hpp>

#include "log_internal.hpp"
#include "setting_value_internal.hpp"

#include <wmoge/core/config.hpp>

#include <algorithm>
#include <cstring>
#include <new>

namespace wmoge::config {

    namespace {

        constexpr usize VALUE_ALIGNMENT = 8; ///< Largest alignment of a schema type.

        constexpr StringView BYTE_ORDER_MARK = "\xef\xbb\xbf";

        [[nodiscard]] constexpr usize get_padded_size(const schema::Type& type) noexcept {
            return (usize{type.size} + VALUE_ALIGNMENT - 1) & ~(VALUE_ALIGNMENT - 1);
        }

        [[nodiscard]] StringView trim(StringView text) noexcept {
            constexpr StringView SPACES = " \t";
            const usize          first  = std::min(text.find_first_not_of(SPACES), text.size());
            text.remove_prefix(first);
            return text.substr(0, text.find_last_not_of(SPACES) + 1);
        }

        [[nodiscard]] const schema::Setting* find_field(const schema::SettingsTable& table, StringView name) noexcept {
            for (const schema::Setting& field : table.fields) {
                if (field.name == name) {
                    return &field;
                }
            }

            return nullptr;
        }

    } // namespace

    Status Settings::initialize(const schema::TypeRegistry& types) noexcept {
        WG_VERIFY(m_storage == nullptr, "Settings can be initialized only once");
        usize count = 0;
        usize size  = 0;
        for (const schema::Type* type : types.types()) {
            if (type->settings) {
                ++count;
                size += get_padded_size(*type);
            }
        }

        if (!count) {
            return StatusCode::Ok;
        }

        static_assert(sizeof(Section) % VALUE_ALIGNMENT == 0 && alignof(Section) <= VALUE_ALIGNMENT);
        m_storage = static_cast<byte*>(m_allocator.try_allocate(
            count * sizeof(Section) + size * COPY_COUNT,
            VALUE_ALIGNMENT,
            WG_ALLOC_META("settings")
        ));
        if (!m_storage) {
            return StatusCode::OutOfMemory;
        }

        m_values     = m_storage + count * sizeof(Section);
        m_copy_size  = size;
        usize offset = 0;
        for (const schema::Type* type : types.types()) {
            if (!type->settings) {
                continue;
            }

            ::new (m_storage + m_section_count * sizeof(Section)) Section{type, offset};
            type->settings->initialize(m_values + offset);
            ++m_section_count;
            offset += get_padded_size(*type);
        }

        for (usize i = 1; i < COPY_COUNT; ++i) {
            std::memcpy(m_values + i * m_copy_size, m_values, m_copy_size);
        }

        return StatusCode::Ok;
    }

    void Settings::apply(Layer layer, StringView text, StringView source) noexcept {
        if (text.size() > MAX_SETTINGS_FILE_SIZE) {
            WG_LOG_ERROR(LOG_CONFIG, "{}: ignored, because it exceeds {} bytes", source, MAX_SETTINGS_FILE_SIZE);
            return;
        }

        if (text.starts_with(BYTE_ORDER_MARK)) {
            text.remove_prefix(BYTE_ORDER_MARK.size());
        }

        for (u32 line_number = 1; !text.empty(); ++line_number) {
            const usize end  = std::min(text.find('\n'), text.size());
            StringView  line = text.substr(0, end);
            text.remove_prefix(std::min(end + 1, text.size()));
            if (line.ends_with('\r')) {
                line.remove_suffix(1);
            }

            line = trim(line);
            if (!line.empty() && !line.starts_with('#')) {
                apply_line(layer, line, source, line_number);
            }
        }
    }

    void Settings::apply_command_line(Span<const StringView> arguments) noexcept {
        for (usize i = 0; i < arguments.size(); ++i) {
            if (arguments[i] != "--set") {
                continue;
            }

            if (++i == arguments.size()) {
                WG_LOG_WARNING(LOG_CONFIG, "command line: --set needs an argument such as render.vsync=false");
                return;
            }

            apply_line(Layer::CommandLine, trim(arguments[i]), "command line", static_cast<u32>(i));
        }
    }

    const void* Settings::get(const schema::Type& type) const noexcept {
        for (const Section& section : sections()) {
            if (section.type->id == type.id) {
                return get_values(section, Copy::Current);
            }
        }

        WG_PANIC("The settings type is not registered");
    }

    Status Settings::change(const schema::Type& type, const void* values) noexcept {
        const byte* const    changed = static_cast<const byte*>(values);
        const Section* const section = type.settings ? find_section(type.settings->section) : nullptr;
        if (!section) {
            return StatusCode::InvalidArgument;
        }

        byte* const current = get_values(*section, Copy::Current);
        for (const schema::Setting& field : type.settings->fields) {
            if (is_equal_value(field, current + field.offset, changed + field.offset)) {
                continue;
            }

            if (!field.user || !is_valid_value(field, changed + field.offset)) {
                WG_LOG_WARNING(
                    LOG_CONFIG,
                    "cannot store {}.{}: {}",
                    type.settings->section,
                    field.name,
                    field.user ? "invalid value" : "players cannot change it"
                );
                return StatusCode::InvalidArgument;
            }
        }

        byte* const player = get_values(*section, Copy::Player);
        for (const schema::Setting& field : type.settings->fields) {
            if (!is_equal_value(field, current + field.offset, changed + field.offset)) {
                copy_value(field, changed + field.offset, player + field.offset);
                copy_value(field, changed + field.offset, current + field.offset);
            }
        }

        return StatusCode::Ok;
    }

    usize Settings::get_max_player_text_size() const noexcept {
        usize size = 0;
        for (const Section& section : sections()) {
            const schema::SettingsTable& table = *section.type->settings;
            for (const schema::Setting& field : table.fields) {
                if (field.user) {
                    size += table.section.size() + field.name.size() + get_max_text_size(field)
                            + StringView(". = \n").size();
                }
            }
        }

        return size;
    }

    StringView Settings::format_player_options(Span<char> destination) const noexcept {
        usize      size   = 0;
        const auto append = [&](StringView text) {
            WG_VERIFY(text.size() <= destination.size() - size);
            std::memmove(destination.data() + size, text.data(), text.size());
            size += text.size();
        };
        for (const Section& section : sections()) {
            const schema::SettingsTable& table  = *section.type->settings;
            const byte* const            game   = get_values(section, Copy::Game);
            const byte* const            player = get_values(section, Copy::Player);
            for (const schema::Setting& field : table.fields) {
                if (!field.user || is_equal_value(field, game + field.offset, player + field.offset)) {
                    continue;
                }

                append(table.section);
                append(".");
                append(field.name);
                append(" = ");
                append(format_value(field, player + field.offset, destination.subspan(size)));
                append("\n");
            }
        }

        return {destination.data(), size};
    }

    void Settings::apply_line(
        Layer                       layer,
        StringView                  line,
        [[maybe_unused]] StringView source,
        [[maybe_unused]] u32        line_number
    ) noexcept {
        WG_ASSERT(layer >= m_layer, "Apply the layers in their order");
        m_layer = layer;

        const usize separator = line.find('=');
        if (separator == StringView::npos) {
            WG_LOG_WARNING(LOG_CONFIG, "{}:{}: expected section.field = value", source, line_number);
            return;
        }

        const StringView       name    = trim(line.substr(0, separator));
        const StringView       value   = trim(line.substr(separator + 1));
        const usize            dot     = name.rfind('.');
        const Section* const   section = dot == StringView::npos ? nullptr : find_section(name.substr(0, dot));
        const schema::Setting* field   = section ? find_field(*section->type->settings, name.substr(dot + 1)) : nullptr;
        if (!field) {
            WG_LOG_WARNING(LOG_CONFIG, "{}:{}: unknown setting '{}'", source, line_number, name);
            return;
        }

        const bool sets_all = layer == Layer::Game || (layer == Layer::CommandLine && WG_ENABLE_NON_RETAIL);
        if (!field->user && !sets_all) {
            WG_LOG_WARNING(LOG_CONFIG, "{}:{}: '{}' cannot be set here", source, line_number, name);
            return;
        }

        byte* const current = get_values(*section, Copy::Current) + field->offset;
        if (!parse_value(*field, value, current)) {
            WG_LOG_WARNING(LOG_CONFIG, "{}:{}: '{}' is not a valid value of '{}'", source, line_number, value, name);
            return;
        }

        if (layer != Layer::CommandLine) {
            copy_value(*field, current, get_values(*section, Copy::Player) + field->offset);
        }

        if (layer == Layer::Game) {
            copy_value(*field, current, get_values(*section, Copy::Game) + field->offset);
        }
    }

    Span<const Settings::Section> Settings::sections() const noexcept {
        return {reinterpret_cast<const Section*>(m_storage), m_section_count};
    }

    const Settings::Section* Settings::find_section(StringView name) const noexcept {
        for (const Section& section : sections()) {
            if (section.type->settings->section == name) {
                return &section;
            }
        }

        return nullptr;
    }

    byte* Settings::get_values(const Section& section, Copy copy) const noexcept {
        return m_values + static_cast<usize>(copy) * m_copy_size + section.offset;
    }

} // namespace wmoge::config
