// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "file_utils_internal.hpp"
#include "log_internal.hpp"

#include <wmoge/core/span.hpp>
#include <wmoge/input/input_files_source.generated.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/path.hpp>
#include <wmoge/project/input_binding_source.generated.hpp>
#include <wmoge/project/input_loader.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization/cooked_file.hpp>
#include <wmoge/serialization_tools/cooking.hpp>
#include <wmoge/serialization_tools/document.hpp>
#include <wmoge/yaml/yaml.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace wmoge::project {

    namespace {

        using input::ActionKind;
        using input::ActionsFileSource;
        using input::DeviceKind;
        using input::Direction;
        using input::SlotDesc;
        using input::Trigger;
        using reflection::ObjectView;
        using serialization_tools::Diagnostics;
        using serialization_tools::ReadMode;

        /** @brief Layout with everything from the one it is based on. */
        struct Layout {
            std::string                          name;
            DeviceKind                           device = DeviceKind::KeyboardMouse;
            std::map<u32, std::vector<SlotDesc>> actions; ///< By their position in all sets.
        };

        struct LayoutFile {
            enum class State : u8 {
                Unread,
                Reading,
                Valid,
                Broken,
            };

            std::string name;
            yaml::Node  root;
            Diagnostics problems;
            State       state = State::Unread;
            Layout      layout;
        };

        /** @brief Reads all files of a folder and collects their problems. */
        class InputFileReader {
        public:
            InputFileReader(io::FileSystem& files, const std::string& folder) {
                yaml::Node root;
                m_problems.push_back({.file = folder + "/actions.yaml", .items = {}});
                if (parse(files, root, m_problems.back())) {
                    static_cast<void>(serialization_tools::read_fields(
                        root,
                        {},
                        ObjectView(m_actions),
                        ReadMode::Replace,
                        m_problems.back()
                    ));
                }

                for (const std::string& path : find_files(files, folder + "/layouts", "yaml")) {
                    LayoutFile       file;
                    const StringView name = io::get_file_name(path);
                    file.name             = std::string(name.substr(0, name.rfind('.')));
                    file.problems.file    = path;
                    if (!parse(files, file.root, file.problems)) {
                        file.state = LayoutFile::State::Broken;
                    }

                    m_layouts.push_back(std::move(file));
                }

                for (LayoutFile& file : m_layouts) {
                    read_layout(file);
                }
            }

            [[nodiscard]] const ActionsFileSource& get_actions() const noexcept { return m_actions; }

            /** @brief Return all layouts without errors. */
            [[nodiscard]] std::vector<Layout> get_layouts() const {
                std::vector<Layout> layouts;
                for (const LayoutFile& file : m_layouts) {
                    if (file.state == LayoutFile::State::Valid) {
                        layouts.push_back(file.layout);
                    }
                }

                return layouts;
            }

            [[nodiscard]] std::vector<Diagnostics> get_problems() const {
                std::vector<Diagnostics> problems;
                for (const Diagnostics& file : m_problems) {
                    if (!file.empty()) {
                        problems.push_back(file);
                    }
                }

                for (const LayoutFile& file : m_layouts) {
                    if (!file.problems.empty()) {
                        problems.push_back(file.problems);
                    }
                }

                return problems;
            }

        private:
            [[nodiscard]] static bool parse(io::FileSystem& files, yaml::Node& out_root, Diagnostics& problems) {
                const Result<std::string> text = read_text(files, problems.file);
                if (!text) {
                    problems.add(0, {}, "cannot read the file");
                    return false;
                }

                const yaml::Error error = yaml::parse(problems.file, text.value(), out_root);
                if (!error.message.empty()) {
                    problems.add(error.line, {}, error.message);
                }

                return error.message.empty();
            }

            /** @brief Read a layout after the one it is based on. */
            void read_layout(LayoutFile& file) {
                if (file.state != LayoutFile::State::Unread) {
                    return;
                }

                file.state = LayoutFile::State::Reading;

                std::optional<DeviceKind> device;
                file.layout.name = file.name;
                if (const yaml::Node* const node = file.root.find("based_on")) {
                    const auto base = std::ranges::find(m_layouts, node->value, &LayoutFile::name);
                    if (base == m_layouts.end()) {
                        file.problems.add(node->line, "based_on", "unknown layout '" + node->value + "'");
                    } else if (base->state == LayoutFile::State::Reading) {
                        file.problems.add(node->line, "based_on", "the layouts are based on each other");
                    } else {
                        read_layout(*base);
                        // A broken base is reported in its own file.
                        file.layout.actions = base->layout.actions;
                        device              = base->layout.device;
                    }
                }

                read_header(file, device);
                for (const yaml::Node& set : file.root.children) {
                    if (set.key != "layout" && set.key != "device" && set.key != "based_on") {
                        read_set(file, set);
                    }
                }

                file.state = file.problems.empty() ? LayoutFile::State::Valid : LayoutFile::State::Broken;
            }

            static void read_header(LayoutFile& file, std::optional<DeviceKind> base_device) {
                const yaml::Node* const name = file.root.find("layout");
                if (!name || name->value != file.name) {
                    const u32 line = name ? name->line : 0;
                    file.problems.add(line, "layout", "expected '" + file.name + "', like the name of the file");
                }

                const yaml::Node* const node = file.root.find("device");
                if (!node) {
                    file.layout.device = base_device.value_or(DeviceKind::KeyboardMouse);
                    if (!base_device && !file.root.find("based_on")) {
                        file.problems.add(0, "device", "the field is missing");
                    }
                } else if (node->value != "KeyboardMouse" && node->value != "Gamepad") {
                    file.problems.add(node->line, "device", "expected KeyboardMouse or Gamepad");
                } else {
                    file.layout.device = node->value == "Gamepad" ? DeviceKind::Gamepad : DeviceKind::KeyboardMouse;
                    if (base_device && *base_device != file.layout.device) {
                        file.problems.add(node->line, "device", "the layout it is based on has another device");
                    }
                }
            }

            void read_set(LayoutFile& file, const yaml::Node& node) const {
                u32 first = 0;
                for (const input::ActionSetSource& set : m_actions.sets) {
                    if (set.name != node.key) {
                        first += static_cast<u32>(set.actions.size());
                        continue;
                    }

                    for (const yaml::Node& item : node.children) {
                        const auto        action = std::ranges::find(set.actions, item.key, &input::ActionSource::name);
                        const std::string path   = node.key + "." + item.key;
                        if (action == set.actions.end()) {
                            file.problems.add(item.line, path, "unknown action");
                            continue;
                        }

                        const auto            index = static_cast<u32>(action - set.actions.begin());
                        std::vector<SlotDesc> slots;
                        read_bindings(file, item, path, action->kind, slots);
                        file.layout.actions[first + index] = std::move(slots);
                    }

                    return;
                }

                file.problems.add(node.line, node.key, "unknown action set");
            }

            /** @brief Read a binding or a list of them. An empty list removes those of the base layout. */
            static void read_bindings(
                LayoutFile&            file,
                const yaml::Node&      node,
                const std::string&     path,
                ActionKind             kind,
                std::vector<SlotDesc>& out_slots
            ) {
                if (node.kind == yaml::Kind::List) {
                    for (usize i = 0; i < node.children.size(); ++i) {
                        const std::string item_path = path + "[" + std::to_string(i) + "]";
                        read_binding(file, node.children[i], item_path, kind, out_slots);
                    }
                } else {
                    read_binding(file, node, path, kind, out_slots);
                }
            }

            static void read_binding(
                LayoutFile&            file,
                const yaml::Node&      node,
                const std::string&     path,
                ActionKind             kind,
                std::vector<SlotDesc>& out_slots
            ) {
                BindingFileSource binding;
                if (node.kind == yaml::Kind::Scalar) {
                    binding.key = node.value;
                } else if (!serialization_tools::read_fields(
                               node,
                               path,
                               ObjectView(binding),
                               ReadMode::Replace,
                               file.problems
                           )) {
                    return;
                }

                SlotDesc slot{
                    .binding   = {},
                    .trigger   = binding.trigger,
                    .invert    = binding.invert,
                    .scale     = binding.scale,
                    .dead_zone = binding.dead_zone,
                };
                usize      count = 0;
                const auto add   = [&](const std::string& key, Direction direction) {
                    if (key.empty()) {
                        return;
                    }

                    ++count;
                    const auto parsed = input::parse_binding(key, file.layout.device);
                    if (!parsed) {
                        file.problems.add(node.line, path, "'" + key + "' is not a key or combination of this device");
                        return;
                    }

                    slot.binding   = *parsed;
                    slot.direction = direction;
                    if (!input::is_usable(slot, kind, file.layout.device)) {
                        file.problems
                            .add(node.line, path, "an action of this kind cannot use '" + key + "' in this way");
                        return;
                    }

                    out_slots.push_back(slot);
                };
                add(binding.key, Direction::None);
                for (const std::string& key : binding.keys) {
                    add(key, Direction::None);
                }

                const bool has_signs = !binding.positive.empty() || !binding.negative.empty();
                const bool has_directions =
                    !binding.up.empty() || !binding.down.empty() || !binding.left.empty() || !binding.right.empty();
                if ((has_signs && kind != ActionKind::Axis) || (has_directions && kind != ActionKind::Axis2D)) {
                    file.problems.add(
                        node.line,
                        path,
                        "only an Axis has 'positive' and 'negative', and only an Axis2D 'up', 'down', 'left' and "
                        "'right'"
                    );
                    return;
                }

                add(binding.positive, Direction::Up);
                add(binding.negative, Direction::Down);
                add(binding.up, Direction::Up);
                add(binding.down, Direction::Down);
                add(binding.left, Direction::Left);
                add(binding.right, Direction::Right);
                if (!count) {
                    file.problems.add(node.line, path, "the binding has no key");
                }
            }

        private:
            ActionsFileSource        m_actions;
            std::vector<LayoutFile>  m_layouts;
            std::vector<Diagnostics> m_problems;
        };

        /** @brief Owns everything that descriptions refer to. */
        struct InputDescs {
            ActionsFileSource                           actions;
            std::vector<Layout>                         layouts;
            std::vector<std::vector<input::ActionDesc>> action_descs;
            std::vector<input::ActionSetDesc>           sets;

            std::vector<std::vector<input::LayoutBindingDesc>> bindings;
            std::vector<input::LayoutDesc>                     layout_descs;

            explicit InputDescs(const InputFileReader& reader)
                : actions(reader.get_actions()),
                  layouts(reader.get_layouts()) {
                for (const input::ActionSetSource& set : actions.sets) {
                    std::vector<input::ActionDesc>& descs = action_descs.emplace_back();
                    for (const input::ActionSource& action : set.actions) {
                        descs.push_back(
                            {.name = action.name, .kind = action.kind, .mode = action.mode, .is_locked = action.locked}
                        );
                    }
                }

                for (usize i = 0; i < actions.sets.size(); ++i) {
                    const input::ActionSetSource& set = actions.sets[i];
                    input::ActionSetDesc          desc{
                        .name            = set.name,
                        .is_pass_through = set.pass_through,
                        .actions         = action_descs[i],
                    };
                    if (set.cursor.present) {
                        desc.cursor = static_cast<platform::CursorMode>(set.cursor.value);
                    }

                    sets.push_back(desc);
                }

                for (const Layout& layout : layouts) {
                    std::vector<input::LayoutBindingDesc>& descs = bindings.emplace_back();
                    for (const auto& [action, slots] : layout.actions) {
                        for (const SlotDesc& slot : slots) {
                            descs.push_back({.action = action, .slot = slot});
                        }
                    }
                }

                for (usize i = 0; i < layouts.size(); ++i) {
                    layout_descs.push_back(
                        {.name = layouts[i].name, .device = layouts[i].device, .bindings = bindings[i]}
                    );
                }
            }

            [[nodiscard]] input::InputFiles get_files() const {
                return {.sets = sets, .layouts = layout_descs, .has_errors = false};
            }
        };

        /** @brief Collects problems that concern several files. */
        class DiagnosticsSink final : public input::InputProblemSink {
        public:
            void report(bool is_error, StringView text) override {
                if (is_error) {
                    problems.add(0, {}, std::string(text));
                }
            }

            Diagnostics problems;
        };

    } // namespace

    struct YamlInputLoader::State {
        explicit State(const InputFileReader& reader)
            : descs(reader) {}

        InputDescs descs;
    };

    YamlInputLoader::YamlInputLoader(std::string folder)
        : m_folder(std::move(folder)) {}

    YamlInputLoader::~YamlInputLoader() = default;

    Result<input::InputFiles> YamlInputLoader::load(io::FileSystem& files, Allocator&) {
        const InputFileReader          reader(files, m_folder);
        const std::vector<Diagnostics> problems = reader.get_problems();
        std::ranges::for_each(problems, report);
        m_state                  = std::make_unique<State>(reader);
        input::InputFiles result = m_state->descs.get_files();
        result.has_errors        = !problems.empty();
        return result;
    }

    void YamlInputLoader::release() {
        m_state.reset();
    }

    bool cook_input_files(io::FileSystem& files, std::vector<byte>& out_file, std::vector<Diagnostics>& out_problems) {
        const std::string folder = "project:/input";
        out_file.clear();
        if (!files.get_info(folder)) {
            return true;
        }

        const InputFileReader reader(files, folder);
        out_problems = reader.get_problems();
        input::InputDataSource data;
        data.sets = reader.get_actions().sets;
        for (const Layout& layout : reader.get_layouts()) {
            input::LayoutSource& target = data.layouts.emplace_back();
            target.name                 = layout.name;
            target.device               = layout.device;
            for (const auto& [action, slots] : layout.actions) {
                for (const SlotDesc& slot : slots) {
                    input::LayoutBinding& binding = target.bindings.emplace_back();
                    binding.action                = action;
                    binding.control               = input::pack(slot.binding.control);
                    binding.held      = {input::pack(slot.binding.held[0]), input::pack(slot.binding.held[1])};
                    binding.trigger   = slot.trigger;
                    binding.direction = slot.direction;
                    binding.invert    = slot.invert;
                    binding.scale     = slot.scale;
                    binding.dead_zone = slot.dead_zone;
                }
            }
        }

        if (!out_problems.empty()) {
            return false;
        }

        DiagnosticsSink sink;
        sink.problems.file = folder;
        std::vector<byte> block;
        if (input::check_input_files(InputDescs(reader).get_files(), sink)
            && serialization_tools::cook_object(ObjectView(data), {}, block, sink.problems)) {
            out_file.resize(serialization::get_cooked_file_size(block));
            if (serialization::write_cooked_file(block, out_file)) {
                return true;
            }

            sink.problems.add(0, {}, "the cooked files are too large");
        }

        out_problems.push_back(std::move(sink.problems));
        return false;
    }

} // namespace wmoge::project
