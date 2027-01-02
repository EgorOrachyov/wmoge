// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/memory/memory_domain.hpp>

#include "emergency_internal.hpp"
#include "memory/memory_domain_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/numeric.hpp>

#include <mutex>

namespace wmoge::memory {
    namespace {

        constexpr MemoryDomainId CAPACITY  = 256;
        constexpr MemoryDomainId NO_PARENT = CAPACITY;

        struct Domain {
            MemoryDomainDesc desc;
            usize            charged = 0; // Includes pending native allocations.
#if WG_ENABLE_STATS || WG_ENABLE_NON_RETAIL
            usize current = 0;
#endif
#if WG_ENABLE_STATS
            usize peak        = 0;
            u64   allocations = 0;
#endif
        };

        constinit std::mutex     accounting;
        constinit Domain         domains[CAPACITY] = {{.desc = {.name = "root", .parent = NO_PARENT}}};
        constinit MemoryDomainId domain_count      = 1;

#if WG_ENABLE_NON_RETAIL
        void report_crossing(const MemoryDomainDesc& desc) noexcept {
            wmoge::detail::EmergencyMessage text;
            text.append("WMOGE memory soft limit exceeded: ");
            text.number(desc.budget.soft_limit);
            text.append(" bytes in ");
            text.append(desc.name);
            text.write();
        }
#endif

    } // namespace

    Result<MemoryDomainId> register_domain(const MemoryDomainDesc& desc) noexcept {
        const std::lock_guard lock(accounting);
        if (desc.name.empty() || desc.parent >= domain_count
            || (desc.budget.hard_limit != 0 && desc.budget.soft_limit > desc.budget.hard_limit)) {
            return StatusCode::InvalidArgument;
        }
        if (domain_count == CAPACITY) {
            return StatusCode::OutOfCapacity;
        }
        const MemoryDomainId id = domain_count++;
        domains[id].desc        = desc;
        return id;
    }

    MemoryDomainStats get_domain_stats(MemoryDomainId id) noexcept {
        const std::lock_guard lock(accounting);
        WG_VERIFY(id < domain_count);
#if WG_ENABLE_STATS
        const auto& domain = domains[id];
        return {domain.current, domain.peak, domain.allocations};
#else
        return {};
#endif
    }

    u32 get_domain_count() noexcept {
        const std::lock_guard lock(accounting);
        return domain_count;
    }

    StringView get_domain_name(MemoryDomainId id) noexcept {
        const std::lock_guard lock(accounting);
        WG_VERIFY(id < domain_count);
        return domains[id].desc.name;
    }

    bool detail::try_reserve_bytes(MemoryDomainId id, usize size) noexcept {
        const std::lock_guard lock(accounting);
        WG_VERIFY(id < domain_count);
        // Preflight the entire chain so a rejected request never changes a descendant.
        for (auto i = id; i != NO_PARENT; i = domains[i].desc.parent) {
            const auto& domain = domains[i];
            const usize hard   = domain.desc.budget.hard_limit;
            usize       total  = 0;
            if (!try_add(domain.charged, size, total) || (hard != 0 && total > hard)) {
                return false;
            }
        }
        for (auto i = id; i != NO_PARENT; i = domains[i].desc.parent) {
            domains[i].charged += size;
        }
        return true;
    }

    void detail::cancel_reservation(MemoryDomainId id, usize size) noexcept {
        const std::lock_guard lock(accounting);
        for (auto i = id; i != NO_PARENT; i = domains[i].desc.parent) {
            WG_VERIFY(domains[i].charged >= size);
            domains[i].charged -= size;
        }
    }

    void detail::commit_reservation([[maybe_unused]] MemoryDomainId id, [[maybe_unused]] usize size) noexcept {
#if WG_ENABLE_NON_RETAIL
        u8    crossings[CAPACITY];
        usize count = 0;
#endif
#if WG_ENABLE_STATS || WG_ENABLE_NON_RETAIL
        {
            const std::lock_guard lock(accounting);
            for (auto i = id; i != NO_PARENT; i = domains[i].desc.parent) {
                auto&                        domain = domains[i];
                [[maybe_unused]] const usize before = domain.current;
                domain.current += size;
    #if WG_ENABLE_STATS
                if (domain.current > domain.peak) {
                    domain.peak = domain.current;
                }
                ++domain.allocations;
    #endif
    #if WG_ENABLE_NON_RETAIL
                const usize soft = domain.desc.budget.soft_limit;
                if (soft != 0 && before <= soft && domain.current > soft) {
                    crossings[count++] = static_cast<u8>(i);
                }
    #endif
            }
        }
#endif
#if WG_ENABLE_NON_RETAIL
        for (usize i = 0; i < count; ++i) {
            report_crossing(domains[crossings[i]].desc);
        }
#endif
    }

    void detail::release_bytes(MemoryDomainId id, usize size) noexcept {
        const std::lock_guard lock(accounting);
        for (auto i = id; i != NO_PARENT; i = domains[i].desc.parent) {
            auto& domain = domains[i];
            WG_VERIFY(domain.charged >= size);
            domain.charged -= size;
#if WG_ENABLE_STATS || WG_ENABLE_NON_RETAIL
            WG_VERIFY(domain.current >= size);
            domain.current -= size;
#endif
        }
    }

} // namespace wmoge::memory
