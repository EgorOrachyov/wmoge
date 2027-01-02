// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/thread.hpp>

#include "log_internal.hpp"
#include "thread_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>

#include <atomic>

namespace wmoge::platform {

    namespace {

        constexpr usize DEFAULT_STACK_SIZE = 1024 * 1024;

        constinit std::atomic<bool> priority_denial_reported{false};

    } // namespace

    Thread::~Thread() {
        WG_VERIFY(!m_joinable, "Join the thread before destroying it");
    }

    Status Thread::start(const ThreadDesc& desc) noexcept {
        WG_VERIFY(!m_joinable, "Join the thread before starting it again");
        WG_VERIFY(desc.function != nullptr);
        WG_VERIFY(desc.name.size() <= MAX_NAME_SIZE);

        m_name.assign(desc.name);
        m_priority = desc.priority;
        m_function = desc.function;
        m_context  = desc.context;

        const usize stack_size = desc.stack_size != 0 ? desc.stack_size : DEFAULT_STACK_SIZE;
        WG_TRY(native::create_thread(stack_size, *this, m_native));
        m_joinable = true;
        return StatusCode::Ok;
    }

    void Thread::join() noexcept {
        WG_VERIFY(m_joinable, "Only a started thread can be joined, and only once");
        native::join_thread(m_native);
        m_native   = 0;
        m_joinable = false;
    }

    void ThreadRunner::run(const Thread& thread) noexcept {
        if (!thread.m_name.empty()) {
            WG_PROFILE_THREAD(thread.m_name.c_str());
            native::set_current_thread_name(thread.m_name);
        }

        if (!native::set_current_thread_priority(thread.m_priority) && !priority_denial_reported.exchange(true)) {
            WG_LOG_WARNING(LOG_PLATFORM, "The OS denied the priority of thread '{}'", thread.m_name.view());
        }

        thread.m_function(thread.m_context);
    }

} // namespace wmoge::platform
