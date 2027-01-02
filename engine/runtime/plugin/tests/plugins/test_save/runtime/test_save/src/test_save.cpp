// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/di/service_registry.hpp>
#include <wmoge/plugin/plugin_context.hpp>
#include <wmoge/plugin/plugin_desc.hpp>
#include <wmoge/save/save_section.hpp>
#include <wmoge/save/save_system.hpp>
#include <wmoge/test_save/quest.generated.hpp>

namespace wmoge::test_save {

    /** @brief Number that the application can see. Offered by it. */
    struct QuestStage {
        u32 value = 0;
    };

    /** @brief Saves the progress of a quest. */
    class Quests final : public save::SaveSection {
    public:
        explicit Quests(save::SaveSystem& saves) noexcept
            : m_saves(saves) {}

        Status initialize(QuestStage* const& stage) noexcept {
            m_stage = stage;
            return m_saves.add_section(*this);
        }

        void shutdown() noexcept { m_saves.remove_section(*this); }

        [[nodiscard]] StringView get_name() const noexcept override { return "test_save.quests"; }
        [[nodiscard]] u32 get_version() const noexcept override { return 1; }

        void capture(save::SaveSnapshot& snapshot) noexcept override {
            snapshot.set_data(snapshot.copy_struct(Quest{.name = "cellar"_sid, .stage = m_stage->value}));
        }

        Status encode(const save::SaveSnapshot& snapshot, save::SaveWriter& writer) noexcept override {
            writer.write_struct("quest"_sid, *snapshot.get_data<Quest>());
            return StatusCode::Ok;
        }

        Status decode(save::SaveReader& reader, u32) noexcept override {
            Quest quest;
            if (!reader.read_struct("quest"_sid, quest) || quest.name != "cellar"_sid) {
                return StatusCode::CorruptData;
            }

            m_stage->value = quest.stage;
            return StatusCode::Ok;
        }

        void reset() noexcept override { m_stage->value = 0; }

    private:
        save::SaveSystem& m_saves;
        QuestStage*       m_stage = nullptr;
    };

} // namespace wmoge::test_save

template<>
struct wmoge::di::ServiceTraits<wmoge::test_save::QuestStage> {
    static constexpr StringView NAME = "test_save.quest_stage";
};

template<>
struct wmoge::di::ServiceTraits<wmoge::test_save::Quests> {
    static constexpr StringView NAME = "test_save.quests";
};

namespace wmoge::test_save {

    namespace {

        Status register_services(plugin::PluginContext& context) {
            auto* const stage = context.find<QuestStage>();
            if (!stage) {
                return StatusCode::NotFound;
            }

            context.services().bind<Quests>().to_self().with<save::SaveSystem>().lifecycle(stage);
            context.services().require<Quests>();
            return StatusCode::Ok;
        }

    } // namespace

} // namespace wmoge::test_save

WG_PLUGIN(test_save, .register_services = &wmoge::test_save::register_services);
