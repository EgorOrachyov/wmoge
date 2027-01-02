// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/flags.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/memory/linear_allocator.hpp>
#include <wmoge/core/memory/memory_block.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rdg/pass.hpp>
#include <wmoge/rdg/resources.hpp>
#include <wmoge/rhi/barrier.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/submission.hpp>

#include <memory>
#include <type_traits>
#include <utility>

namespace wmoge::rdg {

    namespace detail {

        class Compiler;
        class ResourcePool;
        struct BatchNode;
        struct TargetsNode;
        struct TransitionNode;
        struct UseNode;

        struct TransitionList {
            TransitionNode* first = nullptr;
            TransitionNode* last  = nullptr;
        };

        using RecordFunction = void (*)(const void* function, PassContext& context);

    } // namespace detail

    struct RenderGraphDesc {
        usize scratch_size          = 1024 * 1024; ///< Bytes for the passes of one frame. Exceeding them is fatal.
        u32   max_textures          = 256;         ///< Temporary textures in the pool.
        u32   max_buffers           = 256;         ///< Temporary buffers in the pool.
        u32   max_unused_frames     = 8;           ///< Destroy temporary resources after this many frames without use.
        u32   max_tracked_resources = 1024;        ///< Imported resources checked across frames, except in Shipping.
    };

    struct CompileDesc {
        u32 max_batch_count = 1; ///< Command buffers that can be recorded in parallel.
    };

    /** @brief Forwarded to Device::submit. */
    struct SubmitDesc {
        Span<const rhi::SubmitPoint>     wait_points;
        Span<const rhi::SwapchainHandle> swapchains;
    };

    /** @brief Results of the last compilation. */
    struct RenderGraphStats {
        u32 pass_count           = 0; ///< Without removed passes.
        u32 removed_pass_count   = 0;
        u32 batch_count          = 0; ///< Command buffers of the last compiled graph.
        u32 barrier_count        = 0; ///< Single barriers, not calls.
        u32 texture_count        = 0; ///< Temporary textures that passes use.
        u32 reused_texture_count = 0; ///< Those that share a texture with an earlier one of the same frame.
        u64 pool_memory          = 0; ///< Approximate bytes of all temporary resources, including unused ones.
    };

    /**
     * @brief Derives barriers, temporary resources and unused passes from the passes of one frame.
     *
     * Every frame calls begin, adds passes, then calls compile, record for each batch, and submit, all between
     * Device::begin_frame and Device::end_frame. Passes run in the order of the add_pass calls.
     *
     * @par Thread safety
     * Use from one thread, except that different batches can be recorded at the same time.
     */
    class RenderGraph {
    public:
        /** @brief Both dependencies must outlive shutdown. */
        WG_ENGINE_API RenderGraph(Allocator& allocator, rhi::Device& device) noexcept;
        WG_ENGINE_API ~RenderGraph();

        RenderGraph(const RenderGraph&)            = delete;
        RenderGraph& operator=(const RenderGraph&) = delete;

        WG_ENGINE_API Status initialize(const RenderGraphDesc& desc = {}) noexcept;

        /** @brief Destroy the pool before the device shuts down. The destructor does the same. */
        WG_ENGINE_API void shutdown() noexcept;

        /** @brief Drop the previous graph and start an empty one. Submit all recorded batches first. */
        WG_ENGINE_API void begin() noexcept;

        /** @brief The contents are undefined until a pass has written them. */
        [[nodiscard]] WG_ENGINE_API TextureRef create_texture(GraphName name, const TextureDesc& desc) noexcept;
        [[nodiscard]] WG_ENGINE_API BufferRef create_buffer(GraphName name, const BufferDesc& desc) noexcept;

        /** @brief Add a resource that outlives the frame. Import it once per graph. */
        [[nodiscard]] WG_ENGINE_API TextureRef
        import_texture(GraphName name, rhi::TextureHandle texture, const ImportDesc& desc) noexcept;
        [[nodiscard]] WG_ENGINE_API BufferRef
        import_buffer(GraphName name, rhi::BufferHandle buffer, const ImportDesc& desc) noexcept;

        /**
         * @brief Append a pass. `setup(PassBuilder&)` runs at once and declares all resources.
         * `record(PassContext&)` runs during recording unless the pass is removed. It is copied, must be trivially
         * destructible, and everything it refers to must live until recording ends.
         */
        template<typename Setup, typename Record>
        void add_pass(GraphName name, Setup&& setup, Record&& record) {
            using Function = std::decay_t<Record>;
            static_assert(std::is_invocable_v<Setup, PassBuilder&>, "Setup takes a PassBuilder&");
            static_assert(std::is_invocable_v<const Function&, PassContext&>, "Record takes a PassContext&");
            static_assert(std::is_trivially_destructible_v<Function>, "Record functions are never destroyed");

            void* const storage = m_scratch.allocate(sizeof(Function), alignof(Function));
            std::construct_at(static_cast<Function*>(storage), std::forward<Record>(record));
            detail::PassNode& pass = begin_pass(name, storage, [](const void* function, PassContext& context) {
                (*static_cast<const Function*>(function))(context);
            });
            PassBuilder       builder(*this, pass);
            std::forward<Setup>(setup)(builder);
            end_pass(pass);
        }

        /**
         * @brief Remove unused passes, create temporary resources and compute all barriers.
         * After a failure nothing can be recorded, but a smaller graph can begin in the same frame, or `restore` keeps a
         * part of this one.
         */
        WG_ENGINE_API Status compile(const CompileDesc& desc = {}) noexcept;

        /** @brief Passes added to the current graph. */
        [[nodiscard]] u32 get_pass_count() const noexcept { return m_pass_count; }

        /**
         * @brief Continue a graph that could not be compiled with only its first passes. References stay valid, and
         * imported resources still reach their final states. Use it to keep uploads that the owner regards as done.
         */
        WG_ENGINE_API void restore(u32 pass_count) noexcept;

        [[nodiscard]] u32 get_batch_count() const noexcept { return m_batch_count; }

        /** @brief Record one batch into its own command buffer. Different threads need different recording slots. */
        WG_ENGINE_API void record(u32 batch, u32 recording_slot) noexcept;

        /** @brief Record every batch on the calling thread. */
        WG_ENGINE_API void record_all(u32 recording_slot) noexcept;

        /** @brief Submit all batches in graph order after they have been recorded. */
        [[nodiscard]] WG_ENGINE_API Result<rhi::SubmitPoint> submit(const SubmitDesc& desc = {}) noexcept;

        /** @brief Report that the owner of an imported resource changed its state outside the graph. */
        WG_ENGINE_API void set_known_state(
            rhi::TextureHandle        texture,
            Flags<rhi::ResourceState> state,
            Flags<rhi::ShaderStage>   stages = {}
        ) noexcept;
        WG_ENGINE_API void set_known_state(
            rhi::BufferHandle         buffer,
            Flags<rhi::ResourceState> state,
            Flags<rhi::ShaderStage>   stages = {}
        ) noexcept;

        [[nodiscard]] const RenderGraphStats& get_stats() const noexcept { return m_stats; }

        /** @brief Write passes, barriers and texture reuse of the compiled graph to the log. */
        WG_ENGINE_API void log_graph() const noexcept;

    private:
        friend class PassBuilder;
        friend class detail::Compiler;

        enum class State : u8 {
            Idle,
            Building,
            Failed, ///< Not compiled, but the passes still exist.
            Compiled,
        };

        WG_ENGINE_API detail::PassNode&
        begin_pass(GraphName name, const void* function, detail::RecordFunction record) noexcept;
        WG_ENGINE_API void end_pass(detail::PassNode& pass) noexcept;

        detail::ResourceNode& add_resource(GraphName name) noexcept;
        void check_import(const detail::ResourceNode& resource) const noexcept;

        template<typename Tag>
        detail::ResourceNode& resolve(const detail::PassNode& pass, ResourceRef<Tag> resource) const noexcept;

        detail::TargetsNode& get_targets(detail::PassNode& pass) noexcept;
        void add_use(detail::PassNode& pass, const detail::UseNode& use) noexcept;
        void record_pass(const detail::PassNode& pass, rhi::CommandBuffer& command_buffer) const noexcept;

    private:
        Allocator&            m_allocator;
        rhi::Device&          m_device;
        MemoryBlock           m_storage;
        LinearAllocator       m_scratch; ///< Holds every node of the current graph.
        detail::ResourcePool* m_pool = nullptr;

        State                 m_state          = State::Idle;
        u64                   m_graph          = 0;
        detail::PassNode*     m_first_pass     = nullptr;
        detail::PassNode*     m_last_pass      = nullptr;
        detail::ResourceNode* m_first_resource = nullptr;
        detail::ResourceNode* m_last_resource  = nullptr;

        Span<detail::BatchNode>   m_batches;
        Span<rhi::CommandBuffer*> m_command_buffers; ///< Null until its batch is recorded.
        detail::TransitionList    m_final_transitions;
        Span<const rhi::Barrier>  m_final_barriers; ///< Move imported resources to their `after` state.
        u32                       m_batch_count = 0;
        u32                       m_pass_count  = 0;
        RenderGraphStats          m_stats;
    };

} // namespace wmoge::rdg
