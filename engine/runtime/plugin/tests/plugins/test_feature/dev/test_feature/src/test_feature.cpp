// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/di/service_registry.hpp>
#include <wmoge/plugin/plugin_context.hpp>
#include <wmoge/plugin/plugin_desc.hpp>
#include <wmoge/test_base/test_base.hpp>
#include <wmoge/test_feature/chest.generated.hpp>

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

        /** @brief Check that the copied table of an imported struct matches the one of its library. */
        Status register_types(plugin::PluginContext&) {
            const Span<const schema::Field> copy     = schema::type_of<Chest>().fields[0].children;
            const Span<const schema::Field> original = schema::type_of<test_base::Item>().fields;
            if (copy.empty() || copy.size() != original.size()) {
                return StatusCode::CorruptData;
            }

            for (usize i = 0; i < copy.size(); ++i) {
                if (copy[i].kind != original[i].kind || copy[i].offset != original[i].offset
                    || copy[i].target != original[i].target) {
                    return StatusCode::CorruptData;
                }
            }

            return StatusCode::Ok;
        }

        Status register_services(plugin::PluginContext& context) {
            context.services().bind<Feature>().to_self().with<test_base::Counter>().lifecycle();
            context.services().require<Feature>();
            return StatusCode::Ok;
        }

    } // namespace

} // namespace wmoge::test_feature

WG_PLUGIN(
    test_feature,
    .register_types    = &wmoge::test_feature::register_types,
    .register_services = &wmoge::test_feature::register_services
);
