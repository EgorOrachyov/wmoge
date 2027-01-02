// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/settings.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/jobs/job_graph.hpp>
#include <wmoge/jobs/job_registry.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/save/save_settings.generated.hpp>
#include <wmoge/save/save_system.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "io_test_utils.hpp"

namespace wmoge::save {

    namespace {

        /** @brief Saves a number and a block of bytes. */
        class TestSection final : public SaveSection {
        public:
            explicit TestSection(StringView name, u32 version = 1)
                : m_name(name),
                  m_version(version) {}

            [[nodiscard]] StringView get_name() const noexcept override { return m_name; }
            [[nodiscard]] u32 get_version() const noexcept override { return m_version; }

            void capture(SaveSnapshot& snapshot) noexcept override {
                ++captures;
                struct Data {
                    u32              value;
                    Span<const byte> bytes;
                };
                const Data data{value, snapshot.copy(Span<const byte>(bytes))};
                snapshot.set_data(snapshot.copy(data));
                m_encode = [](const SaveSnapshot& source, SaveWriter& writer) {
                    const auto* const copy = source.get_data<Data>();
                    writer.write("value"_sid, copy->value);
                    writer.write_bytes("bytes"_sid, copy->bytes);
                };
            }

            Status encode(const SaveSnapshot& snapshot, SaveWriter& writer) noexcept override {
                m_encode(snapshot, writer);
                return encode_status;
            }

            Status decode(SaveReader& reader, u32 version) noexcept override {
                loaded_version = version;
                reader.read("value"_sid, value);
                const Span<const byte> data = reader.read_bytes("bytes"_sid);
                bytes.assign(data.begin(), data.end());
                return decode_status;
            }

            void reset() noexcept override {
                value = 0;
                bytes.clear();
                ++resets;
            }

            u32               value = 0;
            std::vector<byte> bytes;
            u32               captures       = 0;
            u32               resets         = 0;
            u32               loaded_version = 0;
            Status            encode_status;
            Status            decode_status;

        private:
            StringView m_name;
            u32        m_version;
            void (*m_encode)(const SaveSnapshot&, SaveWriter&) = nullptr;
        };

        class SaveSystemTest : public io::test::IoTest {
        protected:
            void SetUp() override {
                IoTest::SetUp();
                std::vector<std::string> old;
                static_cast<void>(m_files.enumerate("user:/saves", [&](const io::FolderEntry& entry) {
                    old.emplace_back("user:/saves/" + std::string(entry.name));
                }));
                for (const std::string& path : old) {
                    ASSERT_TRUE(m_files.remove_file(path));
                }

                ASSERT_TRUE(schema::register_save(m_types));
                m_types.freeze();
                m_services = std::make_unique<Services>(*this);
                start();
            }

            void TearDown() override {
                stop();
                m_services.reset();
                IoTest::TearDown();
            }

            /** @brief Start a new session of the program. */
            void start(SaveSystemDesc desc = {}) {
                stop();
                m_registry.emplace(m_allocator);
                ASSERT_TRUE(m_registry->initialize());
                m_save
                    .emplace(m_allocator, m_files, m_services->io, m_services->jobs, *m_registry, m_services->settings);
                desc.game  = "Test";
                desc.build = "1.0";
                ASSERT_TRUE(m_save->initialize(desc));
                m_facts.reset();
                m_items.reset();
                ASSERT_TRUE(m_save->add_section(m_facts));
                ASSERT_TRUE(m_save->add_section(m_items));
            }

            void stop() {
                if (m_save) {
                    m_save->remove_section(m_facts);
                    m_save->remove_section(m_items);
                    m_save.reset();
                    m_registry.reset();
                }
            }

            void set(StringView setting) { m_services->settings.apply(config::Layer::Game, setting, "test"); }

            void run_frame() {
                m_save->update();
                const u32 count = m_save->get_capture_count();
                for (u32 i = 0; i < count; ++i) {
                    m_save->capture(i);
                }
            }

            [[nodiscard]] SaveState run_until_done() {
                const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(30);
                while (std::chrono::steady_clock::now() < end) {
                    run_frame();
                    const SaveState state = m_save->get_status().state;
                    if (state == SaveState::Idle || state == SaveState::Open) {
                        return state;
                    }

                    std::this_thread::yield();
                }

                ADD_FAILURE() << "The operation does not end";
                return SaveState::Idle;
            }

            Status save(StringView slot, u32 value) {
                m_facts.value       = value;
                const Status status = m_save->request_save(slot);
                if (!status) {
                    return status;
                }

                EXPECT_EQ(run_until_done(), SaveState::Idle);
                return m_save->get_status().last_save;
            }

            void autosave(u32 value) {
                m_facts.value = value;
                m_save->request_autosave();
                EXPECT_EQ(run_until_done(), SaveState::Idle);
                EXPECT_TRUE(m_save->get_status().last_save);
            }

            Status open_and_load(StringView slot = {}) {
                const Status status = slot.empty() ? m_save->open_newest() : m_save->open(slot);
                if (!status) {
                    return status;
                }

                return run_until_done() == SaveState::Open ? m_save->load() : m_save->get_status().last_open;
            }

            /** @brief Change one byte. Negative offsets count from the end. */
            void damage(StringView path, i64 offset) {
                io::test::Bytes data = read_all(path);
                const usize     at   = static_cast<usize>(offset < 0 ? static_cast<i64>(data.size()) + offset : offset);
                data[at] ^= byte{0x55};
                ASSERT_TRUE(m_files.write_file(path, data));
            }

            [[nodiscard]] const SaveSlot* find(StringView name) const {
                for (const SaveSlot& slot : m_save->get_slots()) {
                    if (slot.name == name) {
                        return &slot;
                    }
                }

                return nullptr;
            }

            struct Services {
                explicit Services(SaveSystemTest& test)
                    : io(test.m_files),
                      settings(test.m_allocator) {
                    EXPECT_TRUE(io.initialize({.thread_count = 2, .max_requests = 8}));
                    EXPECT_TRUE(jobs.initialize({.frame_worker_count = 1u, .background_worker_count = 1u}));
                    EXPECT_TRUE(settings.initialize(test.m_types));
                }

                io::AsyncIo      io;
                jobs::JobSystem  jobs;
                config::Settings settings;
            };

        protected:
            const schema::Type*              m_storage[4]{};
            schema::TypeRegistry             m_types{m_storage};
            std::unique_ptr<Services>        m_services;
            std::optional<jobs::JobRegistry> m_registry;
            std::optional<SaveSystem>        m_save;
            TestSection                      m_facts{"game.facts", 3};
            TestSection                      m_items{"game.items"};
        };

        TEST_F(SaveSystemTest, RestoresAllSections) {
            m_items.bytes = io::test::make_bytes(700'000); // Several blocks that do not shrink.
            m_save->set_progress("hospital", 95.5);
            m_facts.value = 7;
            ASSERT_TRUE(m_save->request_save("slot_1", {.title = "Basement"}));
            EXPECT_EQ(m_save->get_status().state, SaveState::Saving);
            run_frame();
            m_facts.value = 8; // Changes after the capture are not saved.
            EXPECT_EQ(run_until_done(), SaveState::Idle);
            ASSERT_TRUE(m_save->get_status().last_save);
            const std::vector<byte> bytes = m_items.bytes;

            start();
            const SaveSlot* const slot = find("slot_1");
            ASSERT_NE(slot, nullptr);
            EXPECT_TRUE(slot->status);
            EXPECT_EQ(slot->title, "Basement");
            EXPECT_EQ(slot->scene, "hospital");
            EXPECT_EQ(slot->game, "Test");
            EXPECT_EQ(slot->build, "1.0");
            EXPECT_EQ(slot->play_time, 95.5);
            EXPECT_EQ(slot->number, 1u);
            EXPECT_GT(slot->date, 1'700'000'000);

            ASSERT_TRUE(m_save->open("slot_1"));
            EXPECT_EQ(m_save->load(), StatusCode::InvalidArgument);
            ASSERT_EQ(run_until_done(), SaveState::Open);
            EXPECT_EQ(m_facts.value, 0u);
            ASSERT_NE(m_save->get_open_slot(), nullptr);
            EXPECT_EQ(m_save->get_open_slot()->scene, "hospital");
            ASSERT_TRUE(m_save->load());
            EXPECT_EQ(m_save->get_open_slot(), nullptr);
            EXPECT_EQ(m_facts.value, 7u);
            EXPECT_EQ(m_facts.loaded_version, 3u);
            EXPECT_EQ(m_items.bytes, bytes);
        }

        TEST_F(SaveSystemTest, CompressesSections) {
            m_items.bytes.assign(1'000'000, byte{5});
            ASSERT_TRUE(save("slot_1", 1));
            EXPECT_LT(read_all("user:/saves/slot_1.wgsave").size(), 20'000u);
            const std::vector<byte> bytes = m_items.bytes;
            ASSERT_TRUE(open_and_load("slot_1"));
            EXPECT_EQ(m_items.bytes, bytes);
        }

        TEST_F(SaveSystemTest, HandlesMissingAndUnknownSections) {
            ASSERT_TRUE(save("slot_1", 5));
            m_save->remove_section(m_items);
            TestSection quests("game.quests");
            quests.value = 9;
            ASSERT_TRUE(m_save->add_section(quests));
            TestSection copy("game.quests");
            EXPECT_EQ(m_save->add_section(copy), StatusCode::InvalidArgument);

            ASSERT_TRUE(open_and_load("slot_1"));
            EXPECT_EQ(m_facts.value, 5u);
            EXPECT_EQ(quests.value, 0u);
            EXPECT_EQ(quests.resets, 1u);
#if WG_ENABLE_NON_RETAIL
            EXPECT_TRUE(has_log("has no owner and is skipped"));
#endif
            m_save->remove_section(quests);
        }

        TEST_F(SaveSystemTest, FailsLoadIfSectionFails) {
            ASSERT_TRUE(save("slot_1", 5));
            m_facts.decode_status = StatusCode::CorruptData;
            EXPECT_EQ(open_and_load("slot_1"), StatusCode::CorruptData);
            EXPECT_TRUE(has_log("cannot load section 'game.facts' of 'slot_1'"));
            m_facts.decode_status = StatusCode::Ok;

            m_facts.encode_status = StatusCode::Unsupported;
            EXPECT_EQ(save("slot_1", 6), StatusCode::Unsupported);
            m_facts.encode_status = StatusCode::Ok;
            ASSERT_TRUE(open_and_load("slot_1"));
            EXPECT_EQ(m_facts.value, 5u);
        }

        TEST_F(SaveSystemTest, DetectsDamageAnywhere) {
            m_items.bytes = io::test::make_bytes(3'000);
            ASSERT_TRUE(save("slot_1", 5));
            const StringView      path     = "user:/saves/slot_1.wgsave";
            const io::test::Bytes original = read_all(path);
            for (const i64 offset :
                 {i64{0}, i64{9}, i64{200}, i64{447}, i64{448}, i64{500}, i64{560}, i64{-1'000}, i64{-1}}) {
                damage(path, offset);
                m_facts.value = 1;
                EXPECT_EQ(open_and_load("slot_1"), StatusCode::CorruptData) << offset;
                EXPECT_EQ(m_facts.value, 1u);
                ASSERT_TRUE(m_files.write_file(path, original));
                ASSERT_TRUE(m_save->refresh_slots());
            }

            for (const usize size : {usize{0}, usize{100}, usize{448}, original.size() - 1}) {
                ASSERT_TRUE(m_files.write_file(path, Span<const byte>(original).first(size)));
                EXPECT_EQ(open_and_load("slot_1"), StatusCode::CorruptData) << size;
            }

            ASSERT_TRUE(m_files.write_file(path, original));
            EXPECT_TRUE(open_and_load("slot_1"));
            EXPECT_EQ(m_facts.value, 5u);
        }

        TEST_F(SaveSystemTest, ContinuesWithNewestValidSave) {
            EXPECT_EQ(m_save->open_newest(), StatusCode::NotFound);
            EXPECT_EQ(m_save->open("slot_1"), StatusCode::NotFound);
            ASSERT_TRUE(save("slot_c", 1));
            ASSERT_TRUE(save("slot_a", 2));
            ASSERT_TRUE(save("slot_d", 3));
            ASSERT_TRUE(save("slot_b", 4));
            damage("user:/saves/slot_b.wgsave", 10); // Found by its header at startup.
            damage("user:/saves/slot_d.wgsave", -1); // Found when it is opened.
            start();
            EXPECT_EQ(find("slot_b")->status, StatusCode::CorruptData);
            EXPECT_TRUE(find("slot_d")->status);
            ASSERT_TRUE(open_and_load());
            EXPECT_EQ(m_facts.value, 2u);
            EXPECT_EQ(find("slot_d")->status, StatusCode::CorruptData);

            damage("user:/saves/slot_a.wgsave", -1);
            damage("user:/saves/slot_c.wgsave", -1);
            EXPECT_EQ(open_and_load(), StatusCode::NotFound);
        }

        TEST_F(SaveSystemTest, RejectsNewerGame) {
            start({.game_version = 5});
            ASSERT_TRUE(save("slot_1", 1));
            start({.game_version = 4});
            EXPECT_EQ(find("slot_1")->status, StatusCode::VersionMismatch);
            EXPECT_EQ(open_and_load("slot_1"), StatusCode::VersionMismatch);
            start({.game_version = 6});
            EXPECT_TRUE(open_and_load("slot_1"));
        }

        TEST_F(SaveSystemTest, FailedWriteKeepsOldFile) {
            ASSERT_TRUE(save("slot_1", 1));
            const auto replace_root = [&](io::RootAccess access) {
                m_files.remove_root("user");
                ASSERT_TRUE(m_files.add_root({.name = "user", .folder = m_folder, .access = access}));
            };
            replace_root(io::RootAccess::Read);
            EXPECT_EQ(save("slot_1", 2), StatusCode::AccessDenied);
            EXPECT_TRUE(has_log("cannot save 'slot_1'"));
            replace_root(io::RootAccess::ReadWrite);
            EXPECT_EQ(find("slot_1")->number, 1u);
            ASSERT_TRUE(open_and_load("slot_1"));
            EXPECT_EQ(m_facts.value, 1u);
        }

        TEST_F(SaveSystemTest, BlocksSaves) {
            set("save.autosave_interval = 0");
            SaveBlock first  = m_save->block();
            SaveBlock second = m_save->block();
            EXPECT_EQ(m_save->request_save("slot_1"), StatusCode::AccessDenied);
            m_save->request_autosave();
            first.release();
            for (u32 i = 0; i < 5; ++i) {
                run_frame();
            }

            EXPECT_EQ(m_facts.captures, 0u);
            EXPECT_EQ(m_save->get_status().state, SaveState::Saving);
            {
                const SaveBlock moved = std::move(second);
            }

            // Another expensive frame.
            m_save->defer_autosave();
            run_frame();
            EXPECT_EQ(m_facts.captures, 0u);
            run_frame();
            EXPECT_EQ(m_facts.captures, 1u);
            EXPECT_EQ(run_until_done(), SaveState::Idle);
            EXPECT_NE(find("autosave_1"), nullptr);
        }

        TEST_F(SaveSystemTest, NewerRequestsReplaceWaitingOnes) {
            m_facts.value = 1;
            ASSERT_TRUE(m_save->request_save("slot_1", {.title = "first"}));
            run_frame(); // Captured, so later requests wait.
            ASSERT_TRUE(m_save->request_save("slot_2", {.title = "old"}));
            ASSERT_TRUE(m_save->request_save("slot_1", {.title = "second"}));
            ASSERT_TRUE(m_save->request_save("slot_2", {.title = "new"}));
            m_save->request_autosave();
            m_save->request_autosave();
            EXPECT_EQ(run_until_done(), SaveState::Idle);
            EXPECT_EQ(m_facts.captures, 4u);
            EXPECT_EQ(find("slot_2")->title, "new");
            EXPECT_EQ(find("slot_1")->title, "second");
            EXPECT_EQ(m_save->get_slots().size(), 3u);

            EXPECT_EQ(m_save->request_save("Slot"), StatusCode::InvalidArgument);
            EXPECT_EQ(m_save->request_save("../slot"), StatusCode::InvalidArgument);
            EXPECT_EQ(m_save->request_save(""), StatusCode::InvalidArgument);
            const std::string title(129, 'x');
            EXPECT_EQ(m_save->request_save("slot", {.title = title}), StatusCode::InvalidArgument);
        }

        TEST_F(SaveSystemTest, RotatesAutosaves) {
            for (u32 value = 1; value <= 4; ++value) {
                autosave(value);
            }

            EXPECT_EQ(m_save->get_slots().size(), 3u);
            EXPECT_EQ(find("autosave_1")->number, 4u);
            EXPECT_EQ(find("autosave_2")->number, 2u);

            // The next one is the oldest, unless another one is damaged.
            damage("user:/saves/autosave_3.wgsave", 20);
            start();
            autosave(5);
            EXPECT_EQ(find("autosave_3")->number, 5u);
            autosave(6);
            EXPECT_EQ(find("autosave_2")->number, 6u);

            set("save.autosave_count = 0");
            m_save->request_autosave();
            const u32 captures = m_facts.captures;
            EXPECT_EQ(run_until_done(), SaveState::Idle);
            EXPECT_EQ(m_facts.captures, captures);
        }

        TEST_F(SaveSystemTest, AutosavesNeverDisplaceManualSaves) {
            start({.max_slots = 2});
            ASSERT_TRUE(save("slot_1", 1));
            m_facts.value = 2;
            ASSERT_TRUE(m_save->request_save("slot_2"));
            EXPECT_EQ(m_save->request_save("slot_3"), StatusCode::OutOfCapacity);
            run_frame(); // The new slot also counts while it is written.
            EXPECT_EQ(m_save->request_save("slot_3"), StatusCode::OutOfCapacity);
            EXPECT_EQ(run_until_done(), SaveState::Idle);
            for (u32 value = 3; value <= 5; ++value) {
                autosave(value);
            }

            start({.max_slots = 2});
            EXPECT_EQ(m_save->get_slots().size(), 5u);
            for (const StringView name : {"slot_1", "slot_2", "autosave_1", "autosave_2", "autosave_3"}) {
                EXPECT_NE(find(name), nullptr) << name;
            }

            EXPECT_EQ(m_save->request_save("slot_3"), StatusCode::OutOfCapacity);
            ASSERT_TRUE(save("slot_1", 6));
            ASSERT_TRUE(open_and_load("slot_2"));
            EXPECT_EQ(m_facts.value, 2u);
        }

        TEST_F(SaveSystemTest, OpensSlotThatIsStillSaved) {
            // Requested, but not started.
            m_facts.value = 1;
            ASSERT_TRUE(m_save->request_save("slot_1"));
            EXPECT_EQ(m_save->open("slot_2"), StatusCode::NotFound);
            ASSERT_TRUE(open_and_load("slot_1"));
            EXPECT_EQ(m_facts.value, 1u);

            // Captured, but not written.
            m_facts.value = 2;
            ASSERT_TRUE(m_save->request_save("slot_2"));
            run_frame();
            m_facts.value = 3;
            ASSERT_TRUE(open_and_load("slot_2"));
            EXPECT_EQ(m_facts.value, 2u);

            // Delayed by a SaveBlock.
            m_facts.value = 4;
            ASSERT_TRUE(m_save->request_save("slot_3"));
            {
                const SaveBlock block = m_save->block();
                ASSERT_TRUE(m_save->open("slot_3"));
                run_frame();
                run_frame();
                EXPECT_EQ(m_save->get_status().state, SaveState::Opening);
            }

            ASSERT_EQ(run_until_done(), SaveState::Open);
            m_facts.value = 0;
            ASSERT_TRUE(m_save->load());
            EXPECT_EQ(m_facts.value, 4u);
        }

        TEST_F(SaveSystemTest, OpensNewestWhileFirstSaveRuns) {
            EXPECT_EQ(m_save->open_newest(), StatusCode::NotFound);
            m_facts.value = 1;
            ASSERT_TRUE(m_save->request_save("slot_1"));
            ASSERT_TRUE(open_and_load());
            EXPECT_EQ(m_facts.value, 1u);
        }

        TEST_F(SaveSystemTest, TimerRequestsAutosaves) {
            const auto wait = [&](u32 milliseconds) {
                const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
                while (std::chrono::steady_clock::now() < end) {
                    run_frame();
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }

                static_cast<void>(run_until_done());
            };
            set("save.autosave_interval = 0.05");
            wait(100);
            EXPECT_EQ(m_facts.captures, 0u); // No game runs yet.
            m_save->reset();
            wait(200);
            EXPECT_GE(m_facts.captures, 1u);
            const SaveBlock block    = m_save->block();
            const u32       captures = m_facts.captures;
            wait(100);
            EXPECT_EQ(m_facts.captures, captures);
        }

        TEST_F(SaveSystemTest, FailsWithoutCaptureMemory) {
            start({.capture_size = 1'024});
            m_items.bytes = io::test::make_bytes(2'000);
            EXPECT_EQ(save("slot_1", 1), StatusCode::OutOfMemory);
            EXPECT_EQ(find("slot_1"), nullptr);
            m_items.bytes.clear();
            EXPECT_TRUE(save("slot_1", 1));
        }

        TEST_F(SaveSystemTest, CancelsOpening) {
            m_items.bytes = io::test::make_bytes(300'000);
            ASSERT_TRUE(save("slot_1", 1));
            ASSERT_TRUE(save("slot_2", 2));
            for (u32 frames = 0; frames < 6; ++frames) {
                ASSERT_TRUE(m_save->open("slot_1"));
                for (u32 i = 0; i < frames; ++i) {
                    run_frame();
                }

                EXPECT_EQ(m_save->request_save("slot_3"), StatusCode::AccessDenied);
                if (frames % 2) {
                    m_save->close();
                    EXPECT_EQ(m_save->get_status().state, SaveState::Idle);
                }

                ASSERT_TRUE(open_and_load("slot_2"));
                EXPECT_EQ(m_facts.value, 2u);
            }

            ASSERT_TRUE(m_save->open("slot_1"));
            run_frame();
        }

        TEST_F(SaveSystemTest, ShutdownCompletesCapturedSave) {
            m_facts.value = 6;
            ASSERT_TRUE(m_save->request_save("slot_1"));
            run_frame();
            start();
            ASSERT_NE(find("slot_1"), nullptr);
            ASSERT_TRUE(open_and_load("slot_1"));
            EXPECT_EQ(m_facts.value, 6u);

            ASSERT_TRUE(m_save->request_save("slot_2"));
            m_save->update(); // Not captured yet.
            start();
            EXPECT_EQ(find("slot_2"), nullptr);
        }

        TEST_F(SaveSystemTest, RunsInFrameGraph) {
            const StringView             after[] = {"update_saves"};
            const jobs::JobNodeDesc      nodes[] = {{.name = "update_saves"}, {.name = "capture_save", .after = after}};
            const Result<jobs::JobGraph> graph   = jobs::compile(*m_registry, {.name = "frame", .nodes = nodes});
            ASSERT_TRUE(graph);
            jobs::JobGraphInstance frame(m_allocator);
            ASSERT_TRUE(frame.initialize(graph.value()));

            m_facts.value = 11;
            ASSERT_TRUE(m_save->request_save("slot_1"));
            while (m_save->get_status().state != SaveState::Idle) {
                m_services->jobs.execute(frame);
            }

            EXPECT_EQ(m_facts.captures, 1u);
            EXPECT_EQ(m_items.captures, 1u);
            ASSERT_TRUE(open_and_load("slot_1"));
            EXPECT_EQ(m_facts.value, 11u);
        }

    } // namespace

} // namespace wmoge::save
