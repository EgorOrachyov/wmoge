// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/memory/memory_domain.hpp>

namespace wmoge::memory::detail {

    // Reserve before native provisioning, then commit or cancel exactly once.
    [[nodiscard]] bool try_reserve_bytes(MemoryDomainId id, usize size) noexcept;
    void cancel_reservation(MemoryDomainId id, usize size) noexcept;
    void commit_reservation(MemoryDomainId id, usize size) noexcept;
    void release_bytes(MemoryDomainId id, usize size) noexcept;

} // namespace wmoge::memory::detail
