// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/rhi/device.hpp>

#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace wmoge::cooking {

    /** @brief Keeps a GPU device alive that needs no window. */
    class GpuHost {
    public:
        virtual ~GpuHost() = default;

        [[nodiscard]] virtual rhi::Device& get_device() noexcept = 0;
    };

    /** @brief Start a device on the calling thread. Returns null and the reason if there is no suitable GPU. */
    using GpuHostFactory = std::function<std::unique_ptr<GpuHost>(std::string& out_error)>;

    /**
     * @brief Runs the GPU work of processors one after another on a thread of its own.
     * The first task starts the device, so a run that finds all results in the cache needs no GPU.
     */
    class GpuWorker {
    public:
        /** @brief Object that an owner keeps between its tasks. It is destroyed on the thread, before the device. */
        using State = std::shared_ptr<void>;
        using Task  = std::function<void(rhi::Device& device, State& state)>;

        explicit GpuWorker(GpuHostFactory factory);
        ~GpuWorker();

        GpuWorker(const GpuWorker&)            = delete;
        GpuWorker& operator=(const GpuWorker&) = delete;

        /** @brief Run a task and wait for its end. Return false with the reason if there is no device. Any thread. */
        [[nodiscard]] bool run(const void* owner, const Task& task, std::string& out_error);

    private:
        void run_thread();

    private:
        GpuHostFactory               m_factory;
        std::mutex                   m_caller_mutex; ///< Held by the caller whose task runs.
        std::mutex                   m_mutex;        ///< Protects everything below.
        std::condition_variable      m_changed;
        std::thread                  m_thread;
        const Task*                  m_task  = nullptr; ///< Null after it has finished.
        const void*                  m_owner = nullptr;
        std::string                  m_error;
        bool                         m_is_stopping = false;
        std::map<const void*, State> m_states; ///< Used only by the thread.
    };

} // namespace wmoge::cooking
