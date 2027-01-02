// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/debug_draw/shapes.hpp>
#include <wmoge/render/post_process.generated.hpp>
#include <wmoge/render/render_types.hpp>

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <type_traits>

namespace wmoge::render {

    namespace detail {

        struct SceneHandles;

        /** @brief Allocator that several threads share. It takes pages from the pool of all packets. */
        class PacketMemory {
        public:
            static constexpr usize MIN_PAGE_SIZE = 256 * 1024;

            PacketMemory() noexcept = default;
            ~PacketMemory() { clear(); }

            PacketMemory(const PacketMemory&)            = delete;
            PacketMemory& operator=(const PacketMemory&) = delete;

            void initialize(PageAllocator& pages) noexcept { m_pages = &pages; }

            /** @brief Return nothing if the pool is empty or the size exceeds a page. Report it once for each packet. */
            [[nodiscard]] WG_ENGINE_API void* try_allocate(usize size, usize alignment) noexcept;

            /** @brief Return all pages to the pool. */
            WG_ENGINE_API void clear() noexcept;

            [[nodiscard]] usize get_used() const noexcept { return m_used.load(std::memory_order_relaxed); }
            [[nodiscard]] bool is_full() const noexcept { return m_is_full.load(std::memory_order_relaxed); }

        private:
            /** @brief Start of each page. */
            struct Page {
                Page*              next = nullptr;
                std::atomic<usize> used{0}; ///< Can exceed the size after a failed allocation.
            };

            [[nodiscard]] Page* add_page(const Page* full) noexcept;

        private:
            PageAllocator*     m_pages = nullptr;
            std::mutex         m_mutex;
            std::atomic<Page*> m_page{nullptr}; ///< The newest one.
            std::atomic<usize> m_used{0};
            std::atomic<bool>  m_is_full{false};
        };

        /** @brief Linked blocks of changes written by one thread. */
        template<typename T>
        class PacketList {
            static_assert(std::is_trivially_destructible_v<T>);

            struct Block {
                Block* next     = nullptr;
                u32    size     = 0;
                u32    capacity = 0;

                [[nodiscard]] T* get_items() noexcept { return reinterpret_cast<T*>(this + 1); }
            };

            static_assert(alignof(T) <= alignof(Block));

            static constexpr u32 FIRST_CAPACITY = 16;
            static constexpr u32 MAX_CAPACITY   = 1024;
            static_assert(
                sizeof(T) * MAX_CAPACITY < PacketMemory::MIN_PAGE_SIZE - 1024,
                "A block must fit into a page"
            );

        public:
            [[nodiscard]] T* try_push(PacketMemory& memory, const T& value) noexcept {
                if (m_last == nullptr || m_last->size == m_last->capacity) {
                    const u32 capacity =
                        m_last != nullptr ? std::min(m_last->capacity * 2, MAX_CAPACITY) : FIRST_CAPACITY;
                    void* const storage = memory.try_allocate(sizeof(Block) + sizeof(T) * capacity, alignof(Block));
                    if (storage == nullptr) {
                        return nullptr;
                    }

                    auto* const block                            = std::construct_at(static_cast<Block*>(storage));
                    block->capacity                              = capacity;
                    (m_last != nullptr ? m_last->next : m_first) = block;
                    m_last                                       = block;
                }

                ++m_size;
                return std::construct_at(m_last->get_items() + m_last->size++, value);
            }

            template<typename F>
            void for_each(F&& visit) const {
                for (Block* block = m_first; block != nullptr; block = block->next) {
                    for (u32 i = 0; i < block->size; ++i) {
                        visit(block->get_items()[i]);
                    }
                }
            }

            void clear() noexcept { *this = {}; }
            [[nodiscard]] u32 get_size() const noexcept { return m_size; }

        private:
            Block* m_first = nullptr;
            Block* m_last  = nullptr;
            u32    m_size  = 0;
        };

        struct InstanceAdd {
            InstanceHandle                  handle;
            Handle<Mesh>                    mesh;
            const Handle<MaterialInstance>* materials      = nullptr;
            u32                             material_count = 0;
            Affine3                         transform;
            Vec4                            custom;
            Deformation                     deformation   = Deformation::Static;
            i8                              sort_priority = 0;
            u8                              light_group   = 0;
            InstanceFlags                   flags;
        };

        struct TransformChange {
            InstanceHandle handle;
            Affine3        transform;
        };

        struct CustomChange {
            InstanceHandle handle;
            Vec4           custom;
        };

        struct FlagsChange {
            InstanceHandle handle;
            InstanceFlags  flags;
        };

        /** @brief New values of an object, which appears with the first ones. */
        template<typename T, typename Desc>
        struct ObjectChange {
            Handle<T> handle;
            Desc      desc;
        };

        /** @brief Changes of objects whose values are always replaced as a whole. */
        template<typename T, typename Desc>
        struct ObjectChanges {
            PacketList<Handle<T>>             removed;
            PacketList<ObjectChange<T, Desc>> changed;
        };

        struct MaterialParameterChange {
            Handle<MaterialInstance> material;
            StringId                 name;
            Vec4                     value;
        };

        struct MaterialTextureChange {
            Handle<MaterialInstance> material;
            StringId                 name;
            Handle<Texture>          texture;
        };

    } // namespace detail

    /**
     * @brief Changes that one thread adds to a packet. Get it from FramePacket::get_writer.
     *
     * Failures return OutOfCapacity and log the setting that is too small. The change is lost then, so send it again in
     * a later frame.
     */
    class PacketWriter {
    public:
        PacketWriter() noexcept = default;

        PacketWriter(const PacketWriter&)            = delete;
        PacketWriter& operator=(const PacketWriter&) = delete;

        /** @brief Reserve an object at once. It appears when the packet is applied. The mesh must be loaded. */
        [[nodiscard]] WG_ENGINE_API Result<InstanceHandle> add_instance(const MeshInstanceDesc& desc) noexcept;

        /** @brief Remove an object and end its handle. Never use the handle in later calls. */
        WG_ENGINE_API Status remove_instance(InstanceHandle instance) noexcept;

        /** @brief Move an object, at most once per packet. */
        WG_ENGINE_API Status set_transform(InstanceHandle instance, const Affine3& transform) noexcept;
        WG_ENGINE_API Status set_custom(InstanceHandle instance, const Vec4& custom) noexcept;
        WG_ENGINE_API Status set_flags(InstanceHandle instance, InstanceFlags flags) noexcept;

        /** @brief Reserve a light at once. It shines when the packet is applied. The pattern must be loaded. */
        [[nodiscard]] WG_ENGINE_API Result<LightHandle> add_light(const LightDesc& desc) noexcept;

        /** @brief Remove a light and end its handle. Never use the handle in later calls. */
        WG_ENGINE_API Status remove_light(LightHandle light) noexcept;

        /** @brief Replace all values of a light, at most once per packet. */
        WG_ENGINE_API Status set_light(LightHandle light, const LightDesc& desc) noexcept;

        // All other objects follow the same rules as lights.

        [[nodiscard]] WG_ENGINE_API Result<DecalHandle> add_decal(const DecalInstanceDesc& desc) noexcept;
        WG_ENGINE_API Status remove_decal(DecalHandle decal) noexcept;
        WG_ENGINE_API Status set_decal(DecalHandle decal, const DecalInstanceDesc& desc) noexcept;

        [[nodiscard]] WG_ENGINE_API Result<FakeLightHandle> add_fake_light(const FakeLightDesc& desc) noexcept;
        WG_ENGINE_API Status remove_fake_light(FakeLightHandle light) noexcept;
        WG_ENGINE_API Status set_fake_light(FakeLightHandle light, const FakeLightDesc& desc) noexcept;

        [[nodiscard]] WG_ENGINE_API Result<FlareHandle> add_flare(const FlareDesc& desc) noexcept;
        WG_ENGINE_API Status remove_flare(FlareHandle flare) noexcept;
        WG_ENGINE_API Status set_flare(FlareHandle flare, const FlareDesc& desc) noexcept;

        [[nodiscard]] WG_ENGINE_API Result<ProbeVolumeHandle> add_probe_volume(const ProbeVolumeDesc& desc) noexcept;
        WG_ENGINE_API Status remove_probe_volume(ProbeVolumeHandle volume) noexcept;
        WG_ENGINE_API Status set_probe_volume(ProbeVolumeHandle volume, const ProbeVolumeDesc& desc) noexcept;

        [[nodiscard]] WG_ENGINE_API Result<ReflectionProbeHandle>
        add_reflection_probe(const ReflectionProbeDesc& desc) noexcept;
        WG_ENGINE_API Status remove_reflection_probe(ReflectionProbeHandle probe) noexcept;
        WG_ENGINE_API Status
        set_reflection_probe(ReflectionProbeHandle probe, const ReflectionProbeDesc& desc) noexcept;

        [[nodiscard]] WG_ENGINE_API Result<FogVolumeHandle> add_fog_volume(const FogVolumeDesc& desc) noexcept;
        WG_ENGINE_API Status remove_fog_volume(FogVolumeHandle volume) noexcept;
        WG_ENGINE_API Status set_fog_volume(FogVolumeHandle volume, const FogVolumeDesc& desc) noexcept;

        /**
         * @brief Change a parameter for everything that uses a material instance. Parameters with fewer numbers ignore
         * the others. The last change of a packet wins if they come from the same writer.
         */
        WG_ENGINE_API Status
        set_material_parameter(Handle<MaterialInstance> material, StringId name, const Vec4& value) noexcept;

        /** @brief Change a texture, which must be loaded. Null selects a neutral color. */
        WG_ENGINE_API Status
        set_material_texture(Handle<MaterialInstance> material, StringId name, Handle<Texture> texture) noexcept;

    private:
        friend class FramePacket;
        friend class RenderScene;

        void clear() noexcept;

        template<typename T>
        Status push(detail::PacketList<T>& list, const T& value) noexcept;
        template<typename T, typename Desc>
        Status remove_object(detail::ObjectChanges<T, Desc>& changes, Handle<T> handle) noexcept;
        template<typename T, typename Desc>
        Status set_object(detail::ObjectChanges<T, Desc>& changes, Handle<T> handle, const Desc& desc) noexcept;

    private:
        detail::PacketMemory*                                       m_memory  = nullptr;
        detail::SceneHandles*                                       m_handles = nullptr;
        detail::PacketList<detail::InstanceAdd>                     m_added;
        detail::PacketList<InstanceHandle>                          m_removed;
        detail::PacketList<detail::TransformChange>                 m_transforms;
        detail::PacketList<detail::CustomChange>                    m_customs;
        detail::PacketList<detail::FlagsChange>                     m_flags;
        detail::ObjectChanges<Light, LightDesc>                     m_lights;
        detail::ObjectChanges<DecalInstance, DecalInstanceDesc>     m_decals;
        detail::ObjectChanges<FakeLight, FakeLightDesc>             m_fake_lights;
        detail::ObjectChanges<Flare, FlareDesc>                     m_flares;
        detail::ObjectChanges<ProbeVolume, ProbeVolumeDesc>         m_probe_volumes;
        detail::ObjectChanges<ReflectionProbe, ReflectionProbeDesc> m_reflection_probes;
        detail::ObjectChanges<FogVolume, FogVolumeDesc>             m_fog_volumes;
        detail::PacketList<detail::MaterialParameterChange>         m_parameters;
        detail::PacketList<detail::MaterialTextureChange>           m_textures;
        [[maybe_unused]] byte m_padding[64]; ///< Keeps threads from writing to the same cache line.
    };

    /** @brief What the active camera of a scene shows in one frame. */
    struct SceneView {
        Camera              camera;
        FrameTime           time;
        PostProcessSettings post_process;
        ColorTableBlend     color_table_blend;
        bool                camera_cut = false; ///< The camera jumped, so earlier images do not match.
    };

    /**
     * @brief Changes to one scene, collected during one frame.
     *
     * Each scene has two. Simulation fills one while rendering reads the other.
     *
     * @par Thread safety
     * Different threads use different writers at the same time. Everything else belongs to one thread.
     */
    class FramePacket {
    public:
        static constexpr u32 MAX_WRITERS = 128;

        FramePacket() noexcept = default;

        FramePacket(const FramePacket&)            = delete;
        FramePacket& operator=(const FramePacket&) = delete;

        /** @brief Return the writer of one thread, usually selected by JobContext::get_worker_index. */
        [[nodiscard]] PacketWriter& get_writer(u32 worker = 0) noexcept {
            WG_VERIFY(worker < MAX_WRITERS);
            return m_writers[worker];
        }

        /** @brief Keep the last value until the next call in any packet of the scene. */
        void set_sun(const DirectionalLight& sun) noexcept { m_sun = sun; }
        void set_environment(const Environment& environment) noexcept { m_environment = environment; }
        void set_light_groups(const LightGroups& groups) noexcept { m_light_groups = groups; }

        /** @brief Draw the scene in this frame. Without a call, its view stays empty. */
        void set_view(const SceneView& view) noexcept { m_view = view; }
        [[nodiscard]] const Optional<SceneView>& get_view() const noexcept { return m_view; }

        /** @brief Copy the effects that change the image in this frame. */
        WG_ENGINE_API Status set_screen_effects(Span<const ActiveScreenEffect> effects) noexcept;
        [[nodiscard]] Span<const ActiveScreenEffect> get_screen_effects() const noexcept { return m_screen_effects; }

#if WG_ENABLE_NON_RETAIL
        /** @brief Copy the shapes of this frame. Drop those without space and log the setting that is too small. */
        WG_ENGINE_API void set_debug_shapes(
            Span<const debug_draw::DebugLine>  lines,
            Span<const debug_draw::DebugShape> shapes,
            Span<const debug_draw::DebugText>  texts
        ) noexcept;

        [[nodiscard]] Span<const debug_draw::DebugLine> get_debug_lines() const noexcept { return m_debug_lines; }
        [[nodiscard]] Span<const debug_draw::DebugShape> get_debug_shapes() const noexcept { return m_debug_shapes; }
        [[nodiscard]] Span<const debug_draw::DebugText> get_debug_texts() const noexcept { return m_debug_texts; }
#endif

        /** @brief Bytes used by the changes. */
        [[nodiscard]] usize get_memory_size() const noexcept { return m_memory.get_used(); }

        /** @brief Return whether changes are missing because the memory of all packets is used up. */
        [[nodiscard]] bool is_full() const noexcept { return m_memory.is_full(); }

    private:
        friend class RenderScene;

        void initialize(PageAllocator& pages, detail::SceneHandles& handles) noexcept;
        void clear() noexcept;

        /** @brief Return nothing if the memory is full. */
        template<typename T>
        [[nodiscard]] Span<T> copy(Span<const T> items) noexcept;

    private:
        detail::PacketMemory           m_memory;
        PacketWriter                   m_writers[MAX_WRITERS];
        Optional<DirectionalLight>     m_sun;
        Optional<Environment>          m_environment;
        Optional<LightGroups>          m_light_groups;
        Optional<SceneView>            m_view;
        Span<const ActiveScreenEffect> m_screen_effects;
        bool                           m_is_applied = true; ///< An applied or empty packet can be filled again.
#if WG_ENABLE_NON_RETAIL
        Span<const debug_draw::DebugLine>  m_debug_lines;
        Span<const debug_draw::DebugShape> m_debug_shapes;
        Span<const debug_draw::DebugText>  m_debug_texts;
#endif
    };

} // namespace wmoge::render
