// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/di/service_registry.hpp>
#include <wmoge/plugin/plugin_context.hpp>
#include <wmoge/plugin/plugin_desc.hpp>
#include <wmoge/test_base/test_base.hpp>

namespace wmoge::test_feature {

    /** @brief Uses the counter of another plugin library during startup. */
    class Feature {
    public:
        explicit Feature(test_base::Counter& counter) noexcept
            : m_counter(counter) {}

        Status initialize() noexcept {
            m_counter.add(41);
            return StatusCode::Ok;
        }

        void shutdown() noexcept {}

    private:
        test_base::Counter& m_counter;
    };

} // namespace wmoge::test_feature

template<>
struct wmoge::di::ServiceTraits<wmoge::test_feature::Feature> {
    static constexpr StringView NAME = "test_feature.feature";
};

namespace wmoge::test_feature {

    namespace {

        Status register_services(plugin::PluginContext& context) {
            context.services().bind<Feature>().to_self().with<test_base::Counter>().lifecycle();
            context.services().require<Feature>();
            return StatusCode::Ok;
        }

    } // namespace

} // namespace wmoge::test_feature

WG_PLUGIN(test_feature, .register_services = &wmoge::test_feature::register_services);
