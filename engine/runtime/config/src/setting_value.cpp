// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "setting_value_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/platform/unicode.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <system_error>

#if defined(__APPLE__)
    #include <cstdlib>
    #include <xlocale.h>
#endif

namespace wmoge::config {

    namespace {

        /** @brief Enough for the shortest exact form of every number. */
        constexpr usize MAX_NUMBER_SIZE = 32;

        /** @brief Text inside a FixedString, which stores its size before its bytes. */
        [[nodiscard]] StringView get_text(const void* value) noexcept {
            usize size = 0;
            std::memcpy(&size, value, sizeof(size));
            return {static_cast<const char*>(value) + sizeof(size), size};
        }

        void set_text(StringView text, void* out_value) noexcept {
            const usize size  = text.size();
            char* const bytes = static_cast<char*>(out_value) + sizeof(size);
            std::memcpy(out_value, &size, sizeof(size));
            std::memmove(bytes, text.data(), size);
            bytes[size] = '\0';
        }

        /** @brief Text must fit into one line and lose nothing when spaces around it are removed. */
        [[nodiscard]] bool is_valid_text(const schema::Setting& setting, StringView text) noexcept {
            usize limit = setting.capacity;
            if (!setting.maximum.empty()) {
                usize maximum = 0;
                std::from_chars(setting.maximum.data(), setting.maximum.data() + setting.maximum.size(), maximum);
                limit = std::min(limit, maximum);
            }

            const auto is_space = [](char c) { return c == ' ' || c == '\t'; };
            return text.size() <= limit && (text.empty() || (!is_space(text.front()) && !is_space(text.back())))
                   && std::none_of(
                       text.begin(),
                       text.end(),
                       [](char c) { return static_cast<u8>(c) < 0x20 && c != '\t'; }
                   )
                   && platform::is_valid_utf8(text);
        }

        template<typename T>
        [[nodiscard]] bool parse_number(StringView text, T& out_value) noexcept {
            const char* const end = text.data() + text.size();
            if constexpr (std::is_integral_v<T>) {
                const auto result = std::from_chars(text.data(), end, out_value);
                return result.ec == std::errc{} && result.ptr == end;
            } else {
                // The check excludes infinity and values that are not numbers.
                if (text.empty() || text.find_first_not_of("0123456789.eE+-") != StringView::npos) {
                    return false;
                }

#if defined(__APPLE__)
                // The C++ library cannot parse floating-point numbers. A null locale selects the C locale.
                char copy[MAX_NUMBER_SIZE * 4];
                if (text.size() >= sizeof(copy) || text.front() == '+') {
                    return false;
                }

                std::memcpy(copy, text.data(), text.size());
                copy[text.size()] = '\0';
                char* parsed      = nullptr;
                if constexpr (std::is_same_v<T, f32>) {
                    out_value = strtof_l(copy, &parsed, nullptr);
                } else {
                    out_value = strtod_l(copy, &parsed, nullptr);
                }

                return parsed == copy + text.size() && std::isfinite(out_value);
#else
                const auto result = std::from_chars(text.data(), end, out_value);
                return result.ec == std::errc{} && result.ptr == end && std::isfinite(out_value);
#endif
            }
        }

        /** @brief Call a function with a null pointer to the C++ type of a number or enum. */
        template<typename Function>
        auto dispatch_number(StringView type, Function&& function) noexcept {
            if (type == "i8") {
                return function(static_cast<i8*>(nullptr));
            } else if (type == "i16") {
                return function(static_cast<i16*>(nullptr));
            } else if (type == "i32") {
                return function(static_cast<i32*>(nullptr));
            } else if (type == "i64") {
                return function(static_cast<i64*>(nullptr));
            } else if (type == "u8") {
                return function(static_cast<u8*>(nullptr));
            } else if (type == "u16") {
                return function(static_cast<u16*>(nullptr));
            } else if (type == "u32") {
                return function(static_cast<u32*>(nullptr));
            } else if (type == "u64") {
                return function(static_cast<u64*>(nullptr));
            } else if (type == "f32") {
                return function(static_cast<f32*>(nullptr));
            }

            WG_ASSERT(type == "f64");
            return function(static_cast<f64*>(nullptr));
        }

        /** @brief Check limits, and that an enum has a name for the value. */
        template<typename T>
        [[nodiscard]] bool is_valid_number(const schema::Setting& setting, T value) noexcept {
            T limit{};
            if (!setting.values.empty()) {
                return std::any_of(setting.values.begin(), setting.values.end(), [&](const schema::EnumValue& item) {
                    return parse_number(item.value, limit) && limit == value;
                });
            }

            if constexpr (std::is_floating_point_v<T>) {
                if (!std::isfinite(value)) {
                    return false;
                }
            }

            return !(parse_number(setting.minimum, limit) && value < limit)
                   && !(parse_number(setting.maximum, limit) && value > limit);
        }

        template<typename T>
        [[nodiscard]] T load(const void* value) noexcept {
            T result;
            std::memcpy(&result, value, sizeof(T));
            return result;
        }

    } // namespace

    bool parse_value(const schema::Setting& setting, StringView text, void* out_value) noexcept {
        if (setting.type == "string") {
            if (!is_valid_text(setting, text)) {
                return false;
            }

            set_text(text, out_value);
            return true;
        }

        if (setting.type == "bool") {
            if (text != "true" && text != "false") {
                return false;
            }

            *static_cast<bool*>(out_value) = text == "true";
            return true;
        }

        if (!setting.values.empty()) {
            const auto it =
                std::find_if(setting.values.begin(), setting.values.end(), [&](const schema::EnumValue& item) {
                    return item.name == text;
                });
            if (it == setting.values.end()) {
                return false;
            }

            text = it->value;
        }

        return dispatch_number(setting.type, [&]<typename T>(T*) {
            T value{};
            if (!parse_number(text, value) || !is_valid_number(setting, value)) {
                return false;
            }

            std::memcpy(out_value, &value, sizeof(T));
            return true;
        });
    }

    bool is_valid_value(const schema::Setting& setting, const void* value) noexcept {
        if (setting.type == "string") {
            return is_valid_text(setting, get_text(value));
        }

        if (setting.type == "bool") {
            return load<u8>(value) <= 1;
        }

        return dispatch_number(setting.type, [&]<typename T>(T*) { return is_valid_number(setting, load<T>(value)); });
    }

    bool is_equal_value(const schema::Setting& setting, const void* a, const void* b) noexcept {
        if (setting.type == "string") {
            return get_text(a) == get_text(b);
        }

        if (setting.type == "bool") {
            return load<u8>(a) == load<u8>(b);
        }

        return dispatch_number(setting.type, [&]<typename T>(T*) { return std::memcmp(a, b, sizeof(T)) == 0; });
    }

    void copy_value(const schema::Setting& setting, const void* source, void* out_value) noexcept {
        if (setting.type == "string") {
            set_text(get_text(source), out_value);
        } else if (setting.type == "bool") {
            std::memcpy(out_value, source, sizeof(bool));
        } else {
            dispatch_number(setting.type, [&]<typename T>(T*) {
                std::memcpy(out_value, source, sizeof(T));
                return true;
            });
        }
    }

    usize get_max_text_size(const schema::Setting& setting) noexcept {
        usize size = setting.type == "string" ? setting.capacity : MAX_NUMBER_SIZE;
        for (const schema::EnumValue& item : setting.values) {
            size = std::max(size, item.name.size());
        }

        return size;
    }

    StringView format_value(const schema::Setting& setting, const void* value, Span<char> buffer) noexcept {
        if (setting.type == "string") {
            return get_text(value);
        }

        if (setting.type == "bool") {
            return load<bool>(value) ? "true" : "false";
        }

        return dispatch_number(setting.type, [&]<typename T>(T*) -> StringView {
            const T number = load<T>(value);
            T       item{};
            for (const schema::EnumValue& entry : setting.values) {
                if (parse_number(entry.value, item) && item == number) {
                    return entry.name;
                }
            }

            const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), number);
            WG_VERIFY(result.ec == std::errc{});
            return {buffer.data(), static_cast<usize>(result.ptr - buffer.data())};
        });
    }

} // namespace wmoge::config
