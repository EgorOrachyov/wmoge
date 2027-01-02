// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/di/service_traits.hpp>
#include <wmoge/test_base/export.hpp>

namespace wmoge::test_base {

    /** @brief Counts the types that plugins register. Offered by the application. */
    struct TypeLog {
        u32 count = 0;
    };

    class Counter {
    public:
        WG_TEST_BASE_API u32 add(u32 value) noexcept;

    private:
        u32 m_sum = 0;
    };

} // namespace wmoge::test_base

template<>
struct wmoge::di::ServiceTraits<wmoge::test_base::TypeLog> {
    static constexpr StringView NAME = "test_base.type_log";
};

template<>
struct wmoge::di::ServiceTraits<wmoge::test_base::Counter> {
    static constexpr StringView NAME = "test_base.counter";
};
