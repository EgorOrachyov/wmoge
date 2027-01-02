// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/uuid.hpp>

#include <fmt/format.h>

#include <charconv>
#include <type_traits>
#include <utility>

namespace wmoge::detail {

    /** @brief Routes floating-point output through the allocation-free conversion path. */
    template<typename T>
    struct FloatArg {
        T value;
    };

    template<typename T>
    using FormatArg =
        std::conditional_t<std::is_floating_point_v<std::remove_cvref_t<T>>, FloatArg<std::remove_cvref_t<T>>, T>;

    template<typename T>
    decltype(auto) format_arg(T&& value) {
        if constexpr (std::is_floating_point_v<std::remove_cvref_t<T>>) {
            return FormatArg<T>{value};
        } else {
            return std::forward<T>(value);
        }
    }

} // namespace wmoge::detail

namespace fmt {

    /** @brief Formats floating-point values in bounded storage with at most 32 fractional or significant digits. */
    template<typename T>
    struct formatter<wmoge::detail::FloatArg<T>> {
        std::chars_format style     = std::chars_format::general;
        int               precision = -1;

        constexpr auto parse(format_parse_context& context) {
            auto       it  = context.begin();
            const auto end = context.end();
            if (it != end && *it == '.') {
                ++it;
                precision = 0;
                if (it == end || *it < '0' || *it > '9') {
                    report_error("Expected decimal precision");
                }

                while (it != end && *it >= '0' && *it <= '9') {
                    precision = precision * 10 + (*it - '0');
                    if (precision > 32) {
                        report_error("Precision exceeds 32");
                    }
                    ++it;
                }
            }

            if (it != end && *it != '}') {
                switch (*it++) {
                    case 'f':
                        style = std::chars_format::fixed;
                        break;
                    case 'e':
                        style = std::chars_format::scientific;
                        break;
                    case 'g':
                        break;
                    default:
                        report_error("Unsupported floating-point format");
                }

                if (precision < 0) {
                    precision = 6;
                }
            }

            return it;
        }

        template<typename Context>
        auto format(wmoge::detail::FloatArg<T> arg, Context& ctx) const {
            static_assert(sizeof(T) <= 8);
            char       text[352];
            const auto result = precision < 0 ? std::to_chars(text, text + sizeof(text), arg.value)
                                              : std::to_chars(text, text + sizeof(text), arg.value, style, precision);
            WG_VERIFY(result.ec == std::errc{});
            auto out = ctx.out();
            for (auto p = text; p != result.ptr; ++p) {
                *out++ = *p;
            }

            return out;
        }
    };

    /** @brief Writes the static diagnostic name of a status code. */
    template<>
    struct formatter<wmoge::StatusCode> : formatter<string_view> {
        template<typename Context>
        auto format(wmoge::StatusCode code, Context& ctx) const {
            return formatter<string_view>::format(wmoge::to_string(code), ctx);
        }
    };

    /** @brief Formats a status using its underlying code name. */
    template<>
    struct formatter<wmoge::Status> : formatter<wmoge::StatusCode> {
        template<typename Context>
        auto format(wmoge::Status status, Context& ctx) const {
            return formatter<wmoge::StatusCode>::format(status.get_code(), ctx);
        }
    };

    /** @brief Writes the live bytes of a fixed string without its terminator. */
    template<wmoge::usize N>
    struct formatter<wmoge::FixedString<N>> : formatter<string_view> {
        template<typename Context>
        auto format(const wmoge::FixedString<N>& value, Context& ctx) const {
            return formatter<string_view>::format(value.view(), ctx);
        }
    };

    /** @brief Displays the numeric identifier without a name lookup. */
    template<>
    struct formatter<wmoge::StringId> : formatter<wmoge::u64> {
        template<typename Context>
        auto format(wmoge::StringId id, Context& ctx) const {
            return formatter<wmoge::u64>::format(id.hash(), ctx);
        }
    };

    /** @brief Writes the canonical lowercase text with hyphens. */
    template<>
    struct formatter<wmoge::Uuid> : formatter<string_view> {
        template<typename Context>
        auto format(const wmoge::Uuid& id, Context& ctx) const {
            constexpr char DIGITS[] = "0123456789abcdef";
            char           text[36];
            char*          out = text;
            for (wmoge::usize i = 0; i < sizeof(id.bytes); ++i) {
                if (i == 4 || i == 6 || i == 8 || i == 10) {
                    *out++ = '-';
                }

                *out++ = DIGITS[id.bytes[i] >> 4];
                *out++ = DIGITS[id.bytes[i] & 0xF];
            }

            return formatter<string_view>::format(string_view(text, sizeof(text)), ctx);
        }
    };

    /** @brief Displays the packed generation and slot index for diagnostics. */
    template<typename Tag>
    struct formatter<wmoge::Handle<Tag>> : formatter<wmoge::u64> {
        template<typename Context>
        auto format(wmoge::Handle<Tag> h, Context& ctx) const {
            return formatter<wmoge::u64>::format(h.hash(), ctx);
        }
    };

} // namespace fmt

namespace wmoge {

    namespace detail {

        /** @brief Checks a literal against the adapted argument types at compile time. */
        template<typename... Args>
        struct CheckedFormat {
            template<usize N>
            consteval CheckedFormat(const char (&literal)[N])
                : pattern(literal) {}

            fmt::format_string<FormatArg<Args>...> pattern;
        };

    } // namespace detail

    /** @brief Checked literal for bounded runtime formatting. */
    template<typename... Args>
    using FormatString = detail::CheckedFormat<std::type_identity_t<Args>...>;

    namespace detail {

        template<typename... Args>
        usize write_format(Span<char> out, FormatString<Args...> pattern, Args&&... args) {
            WG_VERIFY(!out.empty());
            auto result =
                fmt::format_to_n(out.data(), out.size() - 1, pattern.pattern, format_arg(std::forward<Args>(args))...);
            *result.out = '\0';
            return result.size;
        }

    } // namespace detail

    /** @brief Format into caller storage. The returned view borrows the destination. */
    template<typename... Args>
    Result<StringView> try_format_to(Span<char> out, FormatString<Args...> pattern, Args&&... args) {
        if (out.empty()) {
            return StatusCode::OutOfCapacity;
        }

        const auto size = detail::write_format(out, pattern, std::forward<Args>(args)...);
        if (size >= out.size()) {
            out[0] = '\0';
            return StatusCode::OutOfCapacity;
        }

        return StringView{out.data(), size};
    }

    namespace detail {

        /** @brief Implements format_to as an object to disable argument-dependent lookup. */
        struct FormatTo {
            template<typename... Args>
            StringView operator()(Span<char> out, FormatString<Args...> pattern, Args&&... args) const {
                return try_format_to(out, pattern, std::forward<Args>(args)...).value();
            }
        };

    } // namespace detail

    /**
     * @brief Format into caller storage. Insufficient capacity is fatal.
     * A function would lose overload resolution to the unbounded std::format_to for arguments such as StringView.
     */
    inline constexpr detail::FormatTo format_to{};

    template<usize N, typename... Args>
    Status try_format_to(FixedString<N>& out, FormatString<Args...> pattern, Args&&... args) {
        char text[N + 1];
        auto result = try_format_to(Span<char>{text}, pattern, std::forward<Args>(args)...);
        if (!result) {
            return result.status();
        }

        out.assign(result.value());
        return StatusCode::Ok;
    }

    template<usize N, typename... Args>
    [[nodiscard]] FixedString<N> format(FormatString<Args...> pattern, Args&&... args) {
        FixedString<N> out;
        WG_VERIFY(try_format_to(out, pattern, std::forward<Args>(args)...));
        return out;
    }

} // namespace wmoge
