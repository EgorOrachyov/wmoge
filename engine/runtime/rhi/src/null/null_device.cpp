// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "null/null_device_internal.hpp"

#include "log_internal.hpp"

#include <wmoge/core/alignment.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/memory/memory_utils.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/rhi/validation.hpp>

#include <limits>
#include <memory>

namespace wmoge::rhi {

    namespace {

        constexpr usize BUFFER_ALIGNMENT = BUFFER_BINDING_ALIGNMENT;
        constexpr u32   QUEUE_COUNT      = static_cast<u32>(QueueType::Count);
        constexpr auto  FRAME_DATA_USAGE =
            BufferUsage::ShaderRead | BufferUsage::Index | BufferUsage::IndirectArguments | BufferUsage::CopySource;

        [[nodiscard]] u64 get_texture_size(const TextureDesc& desc) noexcept {
            u64 size = 0;
            for (u32 mip = 0; mip < desc.mip_count; ++mip) {
                const Extent3D extent = get_mip_extent(desc.extent, mip);
                size += get_region_size(desc.format, extent.width, extent.height, extent.depth);
            }

            return size * desc.layer_count;
        }

        template<typename Pool>
        void report_leaks_in(const Pool& pool, [[maybe_unused]] StringView type) noexcept {
            pool.for_each([&](auto, [[maybe_unused]] const auto& resource) {
                WG_LOG_WARNING(LOG_RHI, "Leaked {} '{}'", type, resource.name.view());
            });
        }

    } // namespace

    NullDevice::NullDevice(MemoryDomainId memory_domain) noexcept
        : m_allocator(memory_domain),
          m_buffers(m_allocator),
          m_textures(m_allocator),
          m_views(m_allocator),
          m_samplers(m_allocator),
          m_shaders(m_allocator),
          m_graphics_pipelines(m_allocator),
          m_compute_pipelines(m_allocator),
          m_swapchains(m_allocator),
          m_sampled_table(m_allocator),
          m_sampler_table(m_allocator),
          m_retired_buffers(m_allocator),
          m_retired_textures(m_allocator),
          m_retired_views(m_allocator),
          m_retired_samplers(m_allocator),
          m_notifications(m_allocator),
          m_publishing(m_allocator),
          m_command_buffers_used(m_allocator) {}

    NullDevice::~NullDevice() {
        shutdown();
    }

    Status NullDevice::initialize(const NullDeviceDesc& desc) noexcept {
        WG_VERIFY(!m_is_initialized, "The device is already initialized");
        WG_TRY(validate(desc.device));
        m_is_initialized     = true;
        m_main_thread        = std::this_thread::get_id();
        m_needs_presentation = desc.device.needs_presentation;
        m_lost_submission    = desc.lost_submission;
        m_memory_budget = desc.device.memory_budget == 0 ? std::numeric_limits<u64>::max() : desc.device.memory_budget;

        m_caps.adapter_name.assign("Null device");
        m_caps.adapter_type          = AdapterType::Null;
        m_caps.max_texture_size_2d   = 16'384;
        m_caps.max_texture_size_3d   = 2'048;
        m_caps.max_texture_size_cube = 16'384;
        m_caps.max_texture_layers    = 2'048;
        m_caps.max_anisotropy        = 16;
        m_caps.max_dispatch_groups   = 65'535;
        m_caps.has_mesh_shaders      = true;
        m_caps.max_mesh_groups       = 65'535;
        m_caps.max_draw_count        = std::numeric_limits<u32>::max();
        m_caps.max_buffer_size       = u64{1} << 40;
        m_caps.max_buffer_range      = std::numeric_limits<u32>::max();

        WG_TRY(initialize_pools(desc.device));
        WG_TRY(initialize_command_buffers(desc.device));

        const Result<BufferHandle> frame_buffer = create_buffer({
            .name   = "frame data",
            .size   = desc.device.frame_data_size,
            .usage  = FRAME_DATA_USAGE,
            .memory = MemoryKind::Upload,
        });
        WG_TRY(frame_buffer.status());
        m_frame_buffer = frame_buffer.value();
        m_frame_data   = get_mapped_data(m_frame_buffer);
        return StatusCode::Ok;
    }

    void NullDevice::shutdown() noexcept {
        if (!m_is_initialized) {
            return;
        }

        WG_VERIFY(!m_is_in_frame, "End the frame before shutting down the device");
        publish_notifications();
        if (m_frame_buffer) {
            destroy(m_frame_buffer);
            m_frame_buffer = {};
        }

        const std::lock_guard lock(m_mutex);
        release_retired();
        report_leaks();

        std::destroy_n(m_command_buffers, m_command_buffer_count);
        m_allocator.deallocate(m_command_buffers);
        m_command_buffers      = nullptr;
        m_command_buffer_count = 0;

        m_buffers.release();
        m_textures.release();
        m_views.release();
        m_samplers.release();
        m_shaders.release();
        m_graphics_pipelines.release();
        m_compute_pipelines.release();
        m_swapchains.release();
        m_is_initialized = false;
    }

    bool NullDevice::supports_format(Format format, Flags<TextureUsage> usage) const noexcept {
        return is_valid_usage(format, usage);
    }

    MemoryStats NullDevice::get_memory_stats() const noexcept {
        const std::lock_guard lock(m_mutex);
        return {.used = m_memory_used, .budget = m_memory_budget};
    }

    DeviceStats NullDevice::get_stats() const noexcept {
        const std::lock_guard lock(m_mutex);
        return m_stats;
    }

    Result<BufferHandle> NullDevice::create_buffer(const BufferDesc& desc) noexcept {
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (const Status status = validate(desc, m_caps); !status) {
            return status;
        }

        const std::lock_guard lock(m_mutex);
        if (m_buffers.available() <= m_retired_buffers.size()) {
            return StatusCode::OutOfCapacity;
        }

        if (!has_memory(desc.size)) {
            return StatusCode::OutOfMemory;
        }

        byte* data = nullptr;
        if (desc.memory != MemoryKind::GpuOnly) {
            data = static_cast<byte*>(m_allocator.try_allocate(
                static_cast<usize>(desc.size),
                BUFFER_ALIGNMENT,
                WG_ALLOC_META("null device buffer")
            ));
            if (!data) {
                return StatusCode::OutOfMemory;
            }
        }

        charge(desc.memory, desc.size);
        return m_buffers.emplace(
            NullBuffer{
                .name   = ResourceName(desc.name),
                .size   = desc.size,
                .usage  = desc.usage,
                .memory = desc.memory,
                .data   = data,
            }
        );
    }

    Result<TextureHandle> NullDevice::create_texture(const TextureDesc& desc) noexcept {
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (const Status status = validate(desc, m_caps); !status) {
            return status;
        }

        const std::lock_guard lock(m_mutex);
        return add_texture(desc, false);
    }

    Result<TextureViewHandle> NullDevice::create_view(const TextureViewDesc& desc) noexcept {
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        const std::lock_guard lock(m_mutex);
        const TextureDesc&    texture = m_textures.get(desc.texture).desc;
        if (const Status status = validate(desc, texture); !status) {
            return status;
        }

        if (m_views.available() <= m_retired_views.size()
            || (texture.usage.has(TextureUsage::Sampled) && !m_sampled_table.has_space())) {
            return StatusCode::OutOfCapacity;
        }

        return add_view(desc.texture, desc);
    }

    Result<SamplerHandle> NullDevice::create_sampler(const SamplerDesc& desc) noexcept {
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (const Status status = validate(desc, m_caps); !status) {
            return status;
        }

        const std::lock_guard lock(m_mutex);
        if (m_samplers.available() <= m_retired_samplers.size() || !m_sampler_table.has_space()) {
            return StatusCode::OutOfCapacity;
        }

        return m_samplers.emplace(NullSampler{.name = ResourceName(desc.name), .index = m_sampler_table.acquire()});
    }

    Result<ShaderHandle> NullDevice::create_shader(const ShaderDesc& desc) noexcept {
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (const Status status = validate(desc); !status) {
            return status;
        }

        const std::lock_guard lock(m_mutex);
        if (m_shaders.full()) {
            return StatusCode::OutOfCapacity;
        }

        return m_shaders.emplace(
            NullShader{
                .name   = ResourceName(desc.name),
                .stage  = desc.stage,
                .layout = backend::make_layout(desc.layout)
            }
        );
    }

    Result<GraphicsPipelineHandle> NullDevice::create_pipeline(const GraphicsPipelineDesc& desc) noexcept {
        WG_PROFILE_SCOPE("create graphics pipeline");
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (const Status status = validate(desc); !status) {
            return status;
        }

        NullPipeline pipeline{
            .name = ResourceName(desc.name),
            .info = {
                .color_count  = static_cast<u32>(desc.color_targets.size()),
                .depth_format = desc.depth_format,
                .writes_depth = desc.depth_stencil.writes_depth,
            },
        };
        std::ranges::transform(desc.color_targets, pipeline.info.color_formats.begin(), &ColorTargetDesc::format);

        const std::lock_guard lock(m_mutex);
        const bool            is_mesh  = !desc.mesh_shader.is_null();
        const NullShader&     geometry = m_shaders.get(is_mesh ? desc.mesh_shader : desc.vertex_shader);
        const NullShader*     pixel    = desc.pixel_shader ? &m_shaders.get(desc.pixel_shader) : nullptr;
        pipeline.info.is_mesh          = is_mesh;
        pipeline.info.layout           = geometry.layout;
        if (geometry.stage != (is_mesh ? ShaderStage::Mesh : ShaderStage::Vertex)
            || (pixel && pixel->stage != ShaderStage::Pixel) || (pixel && !pipeline.info.layout.merge(pixel->layout))) {
            WG_LOG_ERROR(LOG_RHI, "Shaders of graphics pipeline '{}' do not fit together", desc.name.view());
            return StatusCode::InvalidArgument;
        }

        if (m_graphics_pipelines.full()) {
            return StatusCode::OutOfCapacity;
        }

        return m_graphics_pipelines.emplace(pipeline);
    }

    Result<ComputePipelineHandle> NullDevice::create_pipeline(const ComputePipelineDesc& desc) noexcept {
        WG_PROFILE_SCOPE("create compute pipeline");
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        const std::lock_guard lock(m_mutex);
        const NullShader&     shader = m_shaders.get(desc.shader);
        if (shader.stage != ShaderStage::Compute) {
            WG_LOG_ERROR(LOG_RHI, "Compute pipeline '{}' needs a compute shader", desc.name.view());
            return StatusCode::InvalidArgument;
        }

        if (m_compute_pipelines.full()) {
            return StatusCode::OutOfCapacity;
        }

        return m_compute_pipelines.emplace(
            NullPipeline{.name = ResourceName(desc.name), .info = {.layout = shader.layout}}
        );
    }

    void NullDevice::destroy(BufferHandle buffer) noexcept {
        const std::lock_guard lock(m_mutex);
        const NullBuffer&     state = m_buffers.get(buffer);
        m_retired_buffers.push_back({.data = state.data, .size = state.size, .memory = state.memory});
        m_buffers.destroy(buffer);
    }

    void NullDevice::destroy(TextureHandle texture) noexcept {
        const std::lock_guard lock(m_mutex);
        WG_VERIFY(!m_textures.get(texture).is_swapchain, "The swapchain owns its images");
        remove_texture(texture);
    }

    void NullDevice::destroy(TextureViewHandle view) noexcept {
        const std::lock_guard  lock(m_mutex);
        const NullTextureView& state   = m_views.get(view);
        NullTexture&           texture = m_textures.get(state.texture);
        WG_VERIFY(texture.default_view != view, "The default view belongs to the texture");
        if (state.next) {
            m_views.get(state.next).previous = state.previous;
        }

        (state.previous ? m_views.get(state.previous).next : texture.first_view) = state.next;
        m_retired_views.push_back(state.sampled_index);
        m_views.destroy(view);
    }

    void NullDevice::destroy(SamplerHandle sampler) noexcept {
        const std::lock_guard lock(m_mutex);
        m_retired_samplers.push_back(m_samplers.get(sampler).index);
        m_samplers.destroy(sampler);
    }

    void NullDevice::destroy(ShaderHandle shader) noexcept {
        const std::lock_guard lock(m_mutex);
        m_shaders.destroy(shader);
    }

    void NullDevice::destroy(GraphicsPipelineHandle pipeline) noexcept {
        const std::lock_guard lock(m_mutex);
        m_graphics_pipelines.destroy(pipeline);
    }

    void NullDevice::destroy(ComputePipelineHandle pipeline) noexcept {
        const std::lock_guard lock(m_mutex);
        m_compute_pipelines.destroy(pipeline);
    }

    TextureViewHandle NullDevice::get_default_view(TextureHandle texture) const noexcept {
        const std::lock_guard lock(m_mutex);
        return m_textures.get(texture).default_view;
    }

    TextureIndex NullDevice::get_shader_index(TextureViewHandle view) const noexcept {
        const std::lock_guard lock(m_mutex);
        const u32             index = m_views.get(view).sampled_index;
        WG_ASSERT(index != 0, "The texture lacks the Sampled usage");
        return {.value = index};
    }

    SamplerIndex NullDevice::get_shader_index(SamplerHandle sampler) const noexcept {
        const std::lock_guard lock(m_mutex);
        return {.value = m_samplers.get(sampler).index};
    }

    Span<byte> NullDevice::get_mapped_data(BufferHandle buffer) const noexcept {
        const std::lock_guard lock(m_mutex);
        const NullBuffer&     state = m_buffers.get(buffer);
        return state.data ? Span<byte>(state.data, static_cast<usize>(state.size)) : Span<byte>{};
    }

    Result<usize> NullDevice::read_pipeline_cache(Span<byte>) noexcept {
        return usize{0};
    }

    Status NullDevice::begin_frame() noexcept {
        WG_PROFILE_SCOPE("begin gpu frame");
        WG_VERIFY(is_main_thread(), "Begin frames on the main thread");
        WG_VERIFY(!m_is_in_frame.exchange(true), "End the previous frame first");
        {
            const std::lock_guard lock(m_mutex);
            release_retired();
            m_frame_used = 0;
        }

        publish_notifications();
        return is_lost() ? StatusCode::DeviceLost : StatusCode::Ok;
    }

    void NullDevice::end_frame() noexcept {
        WG_PROFILE_SCOPE("end gpu frame");
        WG_VERIFY(is_main_thread(), "End frames on the main thread");
        WG_VERIFY(m_is_in_frame, "No frame has begun");
        for (usize list = 0; list < m_command_buffers_used.size(); ++list) {
            for (u32 i = 0; i < m_command_buffers_used[list]; ++i) {
                NullCommandBuffer& command_buffer = m_command_buffers[list * m_command_buffers_per_list + i];
                WG_ASSERT(
                    command_buffer.get_checker().get_state() == backend::CommandChecker::State::Free,
                    "Submit or discard every command buffer before its frame ends"
                );
                command_buffer.get_checker().recycle();
            }

            m_command_buffers_used[list] = 0;
        }

        {
            const std::lock_guard lock(m_mutex);
            m_swapchains.for_each([&](SwapchainHandle, NullSwapchain& swapchain) {
                WG_ASSERT(!swapchain.is_acquired || is_lost(), "Present every acquired image before the frame ends");
                swapchain.is_acquired = false;
            });
        }

        complete_stats();
        m_is_in_frame = false;
    }

    Status NullDevice::wait_idle() noexcept {
        WG_PROFILE_SCOPE("wait for gpu");
        WG_VERIFY(is_main_thread() && !m_is_in_frame, "Wait on the main thread outside a frame");
        {
            const std::lock_guard lock(m_mutex);
            release_retired();
        }

        publish_notifications();
        return is_lost() ? StatusCode::DeviceLost : StatusCode::Ok;
    }

    Result<FrameData> NullDevice::allocate_frame_data(u64 size, u64 alignment) noexcept {
        WG_ASSERT(m_is_in_frame, "Allocate frame data during a frame");
        WG_VERIFY(size != 0 && is_valid_alignment(static_cast<usize>(alignment)));

        const std::lock_guard lock(m_mutex);
        const u64             offset = (m_frame_used + alignment - 1) & ~(alignment - 1);
        if (offset > m_frame_data.size() || size > m_frame_data.size() - offset) {
            return StatusCode::OutOfCapacity;
        }

        m_frame_used = offset + size;
        return FrameData{
            .data   = m_frame_data.subspan(static_cast<usize>(offset), static_cast<usize>(size)),
            .buffer = m_frame_buffer,
            .offset = static_cast<u32>(offset),
        };
    }

    CommandBuffer& NullDevice::acquire_command_buffer(QueueType queue, u32 recording_slot) noexcept {
        WG_VERIFY(m_is_in_frame, "Acquire command buffers during a frame");
        WG_VERIFY(recording_slot < m_recording_slots, "The recording slot exceeds the device limit");
        WG_VERIFY(queue < QueueType::Count);
        const u32 list = recording_slot * QUEUE_COUNT + static_cast<u32>(queue);
        u32&      used = m_command_buffers_used[list];
        WG_VERIFY(used < m_command_buffers_per_list, "The frame exceeds DeviceDesc::max_command_buffers");
        NullCommandBuffer& command_buffer = m_command_buffers[list * m_command_buffers_per_list + used++];
        command_buffer.get_checker().begin();
        return command_buffer;
    }

    void NullDevice::discard(CommandBuffer& command_buffer) noexcept {
        auto& state = static_cast<NullCommandBuffer&>(command_buffer);
        WG_ASSERT(
            state.get_checker().get_state() == backend::CommandChecker::State::Closed,
            "Close the command buffer first"
        );
        state.get_checker().recycle();
    }

    Result<SubmitPoint> NullDevice::submit(const SubmitDesc& desc) noexcept {
        WG_PROFILE_SCOPE("submit gpu work");
        WG_ASSERT(m_is_in_frame, "Submit during a frame");
        WG_VERIFY(desc.queue < QueueType::Count);
        for (CommandBuffer* const command_buffer : desc.command_buffers) {
            auto& state = static_cast<NullCommandBuffer&>(*command_buffer);
            WG_ASSERT(
                state.get_checker().get_state() == backend::CommandChecker::State::Closed,
                "Submit closed command buffers once"
            );
            WG_ASSERT(state.get_queue() == desc.queue, "The command buffer was recorded for another queue");
            state.get_checker().recycle();
        }

        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        for ([[maybe_unused]] const SubmitPoint point : desc.wait_points) {
            WG_ASSERT(is_complete(point), "The submission waits for a point that does not exist");
        }

        {
            const std::lock_guard lock(m_mutex);
            for (const SwapchainHandle handle : desc.swapchains) {
                NullSwapchain& swapchain = m_swapchains.get(handle);
                WG_ASSERT(swapchain.is_acquired, "Acquire the swapchain before rendering to it");
                swapchain.is_rendered = true;
            }
        }

        if (++m_submission_count == m_lost_submission) {
            lose();
            return StatusCode::DeviceLost;
        }

#if WG_ENABLE_STATS
        ++m_frame_stats.submissions;
        m_frame_stats.command_buffers += static_cast<u32>(desc.command_buffers.size());
        for (const CommandBuffer* const command_buffer : desc.command_buffers) {
            m_frame_stats.commands += static_cast<const NullCommandBuffer*>(command_buffer)->get_checker().get_stats();
        }
#endif
        std::atomic<u64>& timeline = m_timelines[static_cast<usize>(desc.queue)];
        return SubmitPoint{.queue = desc.queue, .value = timeline.fetch_add(1, std::memory_order_acq_rel) + 1};
    }

    bool NullDevice::is_complete(SubmitPoint point) const noexcept {
        WG_VERIFY(point.queue < QueueType::Count);
        return point.value <= m_timelines[static_cast<usize>(point.queue)].load(std::memory_order_acquire) || is_lost();
    }

    Status NullDevice::notify(SubmitPoint point, CompletionQueue& queue, u64 user_data) noexcept {
        WG_ASSERT(is_complete(point), "The point does not exist");
        const Completion completion{.status = StatusCode::DeviceLost, .user_data = user_data, .point = point};
        {
            const std::lock_guard lock(m_mutex);
            if (m_notifications.full() || !queue.try_reserve()) {
                return StatusCode::OutOfCapacity;
            }

            if (!is_lost()) {
                m_notifications.push_back({.queue = &queue, .completion = completion});
                return StatusCode::Ok;
            }
        }

        queue.publish(completion);
        return StatusCode::Ok;
    }

    Result<SwapchainHandle> NullDevice::create_swapchain(const SwapchainDesc& desc) noexcept {
        WG_VERIFY(is_main_thread(), "Create swapchains on the main thread");
        WG_VERIFY(m_needs_presentation, "Enable DeviceDesc::needs_presentation to create swapchains");
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (const Status status = validate(desc); !status) {
            return status;
        }

        const SwapchainInfo info{
            .format       = Format::Bgra8UnormSrgb,
            .width        = desc.width,
            .height       = desc.height,
            .present_mode = desc.present_mode,
        };
        const std::lock_guard lock(m_mutex);
        if (m_swapchains.full()) {
            return StatusCode::OutOfCapacity;
        }

        const Result<TextureHandle> image = add_image(desc.name, info);
        if (!image) {
            return image.status();
        }

        return m_swapchains.emplace(
            NullSwapchain{.name = ResourceName(desc.name), .info = info, .image = image.value()}
        );
    }

    void NullDevice::destroy(SwapchainHandle swapchain) noexcept {
        WG_VERIFY(is_main_thread() && !m_is_in_frame, "Destroy swapchains on the main thread outside a frame");
        const std::lock_guard lock(m_mutex);
        remove_texture(m_swapchains.get(swapchain).image);
        m_swapchains.destroy(swapchain);
    }

    Status NullDevice::resize(SwapchainHandle swapchain, u32 width, u32 height) noexcept {
        WG_VERIFY(is_main_thread(), "Resize swapchains on the main thread");
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (width == 0 || height == 0) {
            return StatusCode::InvalidArgument;
        }

        const std::lock_guard lock(m_mutex);
        NullSwapchain&        state = m_swapchains.get(swapchain);
        WG_VERIFY(!state.is_acquired, "Present the acquired image before resizing");
        SwapchainInfo info = state.info;
        info.width         = width;
        info.height        = height;

        const Result<TextureHandle> image = add_image(state.name.view(), info);
        WG_TRY(image.status());
        remove_texture(state.image);
        state.image = image.value();
        state.info  = info;
        return StatusCode::Ok;
    }

    SwapchainInfo NullDevice::get_swapchain_info(SwapchainHandle swapchain) const noexcept {
        const std::lock_guard lock(m_mutex);
        return m_swapchains.get(swapchain).info;
    }

    Result<SwapchainImage> NullDevice::acquire(SwapchainHandle swapchain) noexcept {
        WG_PROFILE_SCOPE("acquire swapchain image");
        WG_VERIFY(is_main_thread() && m_is_in_frame, "Acquire images on the main thread during a frame");
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        const std::lock_guard lock(m_mutex);
        NullSwapchain&        state = m_swapchains.get(swapchain);
        WG_VERIFY(!state.is_acquired, "The swapchain already has an acquired image");
        state.is_acquired = true;
        state.is_rendered = false;
        return SwapchainImage{.state = SwapchainState::Ready, .texture = state.image};
    }

    Status NullDevice::present(Span<const SwapchainHandle> swapchains) noexcept {
        WG_PROFILE_SCOPE("present");
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        const std::lock_guard lock(m_mutex);
        for (const SwapchainHandle handle : swapchains) {
            NullSwapchain& swapchain = m_swapchains.get(handle);
            WG_ASSERT(swapchain.is_acquired, "Acquire the image before presenting it");
            WG_ASSERT(swapchain.is_rendered, "Name the swapchain in the submission that renders to it");
            swapchain.is_acquired = false;
        }

        return StatusCode::Ok;
    }

    BufferInfo NullDevice::get_info(BufferHandle buffer) const noexcept {
        const std::lock_guard lock(m_mutex);
        const NullBuffer&     state = m_buffers.get(buffer);
        return {.size = state.size, .usage = state.usage};
    }

    TextureInfo NullDevice::get_info(TextureHandle texture) const noexcept {
        const std::lock_guard lock(m_mutex);
        const NullTexture&    state = m_textures.get(texture);
        return {.desc = state.desc, .is_swapchain = state.is_swapchain};
    }

    TextureViewInfo NullDevice::get_info(TextureViewHandle view) const noexcept {
        const std::lock_guard  lock(m_mutex);
        const NullTextureView& state = m_views.get(view);
        return {.texture = state.texture, .range = state.range};
    }

    PipelineInfo NullDevice::get_info(GraphicsPipelineHandle pipeline) const noexcept {
        const std::lock_guard lock(m_mutex);
        return m_graphics_pipelines.get(pipeline).info;
    }

    PipelineInfo NullDevice::get_info(ComputePipelineHandle pipeline) const noexcept {
        const std::lock_guard lock(m_mutex);
        return m_compute_pipelines.get(pipeline).info;
    }

    void NullDevice::verify(SamplerHandle sampler) const noexcept {
        const std::lock_guard lock(m_mutex);
        WG_VERIFY(m_samplers.is_valid(sampler), "Stale sampler handle");
    }

    Status NullDevice::initialize_pools(const DeviceDesc& desc) noexcept {
        const ResourceLimits& limits = desc.limits;
        const AllocationMeta  meta   = WG_ALLOC_META("null device resources");
        WG_TRY(m_buffers.try_reserve(limits.buffers, meta));
        WG_TRY(m_textures.try_reserve(limits.textures, meta));
        WG_TRY(m_views.try_reserve(limits.texture_views, meta));
        WG_TRY(m_samplers.try_reserve(limits.samplers, meta));
        WG_TRY(m_shaders.try_reserve(limits.shaders, meta));
        WG_TRY(m_graphics_pipelines.try_reserve(limits.graphics_pipelines, meta));
        WG_TRY(m_compute_pipelines.try_reserve(limits.compute_pipelines, meta));
        WG_TRY(m_swapchains.try_reserve(limits.swapchains, meta));
        WG_TRY(m_sampled_table.try_reserve(limits.sampled_textures, meta));
        WG_TRY(m_sampler_table.try_reserve(limits.samplers, meta));
        WG_TRY(m_retired_buffers.try_reserve(limits.buffers, meta));
        WG_TRY(m_retired_textures.try_reserve(limits.textures, meta));
        WG_TRY(m_retired_views.try_reserve(limits.texture_views, meta));
        WG_TRY(m_retired_samplers.try_reserve(limits.samplers, meta));
        WG_TRY(m_notifications.try_reserve(desc.max_notifications, meta));
        return m_publishing.try_reserve(desc.max_notifications, meta);
    }

    Status NullDevice::initialize_command_buffers(const DeviceDesc& desc) noexcept {
        const AllocationMeta meta  = WG_ALLOC_META("null device command buffers");
        const usize          lists = static_cast<usize>(desc.recording_slot_count) * QUEUE_COUNT;
        const usize          count = lists * desc.max_command_buffers;
        WG_TRY(m_command_buffers_used.try_reserve(lists, meta));
        m_command_buffers = try_allocate_storage<NullCommandBuffer>(m_allocator, count, meta);
        if (!m_command_buffers) {
            return StatusCode::OutOfMemory;
        }

        m_recording_slots          = desc.recording_slot_count;
        m_command_buffers_per_list = desc.max_command_buffers;
        for (usize list = 0; list < lists; ++list) {
            m_command_buffers_used.push_back(0);
            for (u32 i = 0; i < m_command_buffers_per_list; ++i) {
                std::construct_at(
                    m_command_buffers + m_command_buffer_count++,
                    *this,
                    static_cast<QueueType>(list % QUEUE_COUNT)
                );
            }
        }

        return StatusCode::Ok;
    }

    void NullDevice::report_leaks() noexcept {
        report_leaks_in(m_buffers, "buffer");
        report_leaks_in(m_samplers, "sampler");
        report_leaks_in(m_shaders, "shader");
        report_leaks_in(m_graphics_pipelines, "graphics pipeline");
        report_leaks_in(m_compute_pipelines, "compute pipeline");
        report_leaks_in(m_swapchains, "swapchain");
        m_textures.for_each([](TextureHandle, const NullTexture& texture) {
            if (!texture.is_swapchain) {
                WG_LOG_WARNING(LOG_RHI, "Leaked texture '{}'", texture.name.view());
            }
        });
        m_buffers.for_each([&](BufferHandle, const NullBuffer& buffer) { m_allocator.deallocate(buffer.data); });
    }

    bool NullDevice::has_memory(u64 size) const noexcept {
        u64 available = m_memory_budget;
        for (const u64 used : m_memory_used) {
            available -= used;
        }

        return size <= available;
    }

    Result<TextureHandle> NullDevice::add_image(DebugName name, const SwapchainInfo& info) noexcept {
        const TextureDesc desc{
            .name   = name,
            .format = info.format,
            .extent = {.width = info.width, .height = info.height},
            .usage  = TextureUsage::RenderTarget | TextureUsage::CopyDestination,
        };
        if (const Status status = validate(desc, m_caps); !status) {
            return status;
        }

        return add_texture(desc, true);
    }

    Result<TextureHandle> NullDevice::add_texture(const TextureDesc& desc, bool is_swapchain) noexcept {
        if (m_textures.available() <= m_retired_textures.size() || m_views.available() <= m_retired_views.size()
            || (desc.usage.has(TextureUsage::Sampled) && !m_sampled_table.has_space())) {
            return StatusCode::OutOfCapacity;
        }

        const u64 size = get_texture_size(desc);
        if (!has_memory(size)) {
            return StatusCode::OutOfMemory;
        }

        charge(MemoryKind::GpuOnly, size);
        const TextureHandle handle = m_textures.emplace(
            NullTexture{.name = ResourceName(desc.name), .desc = desc, .size = size, .is_swapchain = is_swapchain}
        );
        NullTexture& texture = m_textures.get(handle);
        texture.desc.name    = {};
        texture.default_view = add_view(handle, {.name = desc.name, .texture = handle, .type = desc.type});
        return handle;
    }

    TextureViewHandle NullDevice::add_view(TextureHandle texture, const TextureViewDesc& desc) noexcept {
        NullTexture&            owner = m_textures.get(texture);
        const TextureViewHandle view  = m_views.emplace(
            NullTextureView{
                .texture       = texture,
                .type          = desc.type,
                .range         = resolve(desc.range, owner.desc),
                .sampled_index = owner.desc.usage.has(TextureUsage::Sampled) ? m_sampled_table.acquire() : 0,
                .next          = owner.first_view,
            }
        );
        if (owner.first_view) {
            m_views.get(owner.first_view).previous = view;
        }

        owner.first_view = view;
        return view;
    }

    void NullDevice::remove_texture(TextureHandle texture) noexcept {
        const NullTexture& state = m_textures.get(texture);
        for (TextureViewHandle view = state.first_view; view;) {
            const NullTextureView&  current = m_views.get(view);
            const TextureViewHandle next    = current.next;
            m_retired_views.push_back(current.sampled_index);
            m_views.destroy(view);
            view = next;
        }

        m_retired_textures.push_back(state.size);
        m_textures.destroy(texture);
    }

    void NullDevice::release_retired() noexcept {
        for (const RetiredBuffer& buffer : m_retired_buffers) {
            m_allocator.deallocate(buffer.data);
            refund(buffer.memory, buffer.size);
        }

        for (const u64 size : m_retired_textures) {
            refund(MemoryKind::GpuOnly, size);
        }

        for (const u32 index : m_retired_views) {
            m_sampled_table.release(index);
        }

        for (const u32 index : m_retired_samplers) {
            m_sampler_table.release(index);
        }

        m_retired_buffers.clear();
        m_retired_textures.clear();
        m_retired_views.clear();
        m_retired_samplers.clear();
    }

    void NullDevice::complete_stats() noexcept {
#if WG_ENABLE_STATS
        DeviceStats stats = m_frame_stats;
        m_frame_stats     = {};
        {
            const std::lock_guard lock(m_mutex);
            stats.memory           = {.used = m_memory_used, .budget = m_memory_budget};
            stats.sampled_textures = m_sampled_table.get_size();
            stats.samplers         = m_sampler_table.get_size();
            stats.frame_data_used  = m_frame_used;
            m_stats                = stats;
        }

        report_stats(stats);
#endif
    }

    void NullDevice::lose() noexcept {
        {
            const std::lock_guard lock(m_mutex);
            m_is_lost.store(true, std::memory_order_release);
        }

        WG_LOG_ERROR(LOG_RHI, "The device is lost: simulated at submission {}", m_submission_count);
        publish_notifications();
    }

    void NullDevice::publish_notifications() noexcept {
        {
            const std::lock_guard lock(m_mutex);
            m_publishing.clear();
            m_publishing.append(m_notifications.as_span());
            m_notifications.clear();
        }

        const Status status = is_lost() ? StatusCode::DeviceLost : StatusCode::Ok;
        for (Notification& notification : m_publishing) {
            notification.completion.status = status;
            notification.queue->publish(notification.completion);
        }
    }

} // namespace wmoge::rhi
