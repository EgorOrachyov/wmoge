// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/cooking/gpu_worker.hpp>

#include <utility>

namespace wmoge::cooking {

    GpuWorker::GpuWorker(GpuHostFactory factory)
        : m_factory(std::move(factory)) {}

    GpuWorker::~GpuWorker() {
        if (m_thread.joinable()) {
            {
                const std::scoped_lock lock(m_mutex);
                m_is_stopping = true;
            }

            m_changed.notify_all();
            m_thread.join();
        }
    }

    bool GpuWorker::run(const void* owner, const Task& task, std::string& out_error) {
        const std::scoped_lock caller(m_caller_mutex);
        std::unique_lock       lock(m_mutex);
        m_task  = &task;
        m_owner = owner;
        if (!m_thread.joinable()) {
            m_thread = std::thread([this] { run_thread(); });
        }

        m_changed.notify_all();
        m_changed.wait(lock, [&] { return m_task == nullptr; });
        out_error = m_error;
        return m_error.empty();
    }

    void GpuWorker::run_thread() {
        // Only this thread creates, uses and destroys the device.
        std::string                    error;
        const std::unique_ptr<GpuHost> host = m_factory(error);
        std::unique_lock               lock(m_mutex);
        m_error = host ? std::string() : error.empty() ? "there is no GPU" : error;
        while (true) {
            m_changed.wait(lock, [&] { return m_task != nullptr || m_is_stopping; });
            if (!m_task) {
                break;
            }

            const Task&       task  = *m_task;
            const void* const owner = m_owner;
            if (host) {
                lock.unlock();
                task(host->get_device(), m_states[owner]);
                lock.lock();
            }

            m_task = nullptr;
            m_changed.notify_all();
        }

        m_states.clear();
    }

} // namespace wmoge::cooking
