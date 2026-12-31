// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/cooking/package_writer.hpp>

#include <wmoge/asset/manifest_source.generated.hpp>
#include <wmoge/asset/package_format.hpp>
#include <wmoge/core/checksum.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/ddc/cooked_file.hpp>
#include <wmoge/io/path.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization/cooked_file.hpp>
#include <wmoge/serialization_tools/cooking.hpp>

#include <algorithm>
#include <bit>
#include <map>

namespace wmoge::cooking {

    namespace {

        using serialization_tools::Diagnostics;

        /** @brief Return the path of a file in a folder, or an empty text if it is invalid. */
        [[nodiscard]] std::string join(const std::string& folder, const std::string& name) {
            char                     buffer[io::MAX_PATH_SIZE + 1];
            const Result<StringView> path = io::join_path(folder, name, buffer);
            return path ? std::string(path.value()) : std::string();
        }

        /** @brief One package that is being written. */
        class PackageBuild {
        public:
            PackageBuild(io::FileSystem& files, Diagnostics& diagnostics)
                : m_files(files),
                  m_diagnostics(diagnostics) {}

            void add_assets(const std::vector<std::string>& paths);
            void add_name(const std::string& name, asset::AssetId asset);
            [[nodiscard]] bool write(const std::string& folder, const std::string& name);

        private:
            struct Input {
                std::string      path;
                ddc::CookedTable table{};
            };

            void add_pieces(const ddc::CookedTable& table, asset::ManifestAssetSource& asset);
            void add_dependencies(const Input& input, asset::ManifestAssetSource& asset);
            [[nodiscard]] bool cook_manifest(std::vector<byte>& out_block);
            [[nodiscard]] Status write_package(const std::string& path);
            [[nodiscard]] Status copy_blocks(io::FileWriter& writer, const Input& input);
            void report(std::string message) { m_diagnostics.add(0, {}, std::move(message)); }

        private:
            io::FileSystem&               m_files;
            Diagnostics&                  m_diagnostics;
            std::vector<Input>            m_inputs;  ///< Sorted by ID.
            std::map<asset::AssetId, u32> m_indices; ///< Position of each input.
            asset::ManifestSource         m_manifest;
            u64                           m_size = asset::PACKAGE_HEADER_SIZE;
        };

        void PackageBuild::add_assets(const std::vector<std::string>& paths) {
            for (const std::string& path : paths) {
                Input input{.path = path};
                if (const Status status = input.table.read(m_files, path); status) {
                    m_inputs.push_back(std::move(input));
                } else {
                    report(fmt::format("cannot read '{}': {}", path, status));
                }
            }

            std::ranges::sort(m_inputs, {}, [](const Input& input) { return input.table.get_id(); });
            for (u32 i = 0; i < m_inputs.size(); ++i) {
                if (!m_indices.emplace(m_inputs[i].table.get_id(), i).second) {
                    report(fmt::format("asset {} was added twice", m_inputs[i].table.get_id().uuid()));
                }
            }

            for (const Input& input : m_inputs) {
                const Span<const char>     type = input.table.get().type.view();
                asset::ManifestAssetSource asset;
                asset.id   = input.table.get().id;
                asset.type = std::string(type.begin(), type.end());
                add_pieces(input.table, asset);
                add_dependencies(input, asset);
                m_manifest.assets.push_back(std::move(asset));
            }
        }

        void PackageBuild::add_pieces(const ddc::CookedTable& table, asset::ManifestAssetSource& asset) {
            asset.first_piece = static_cast<u32>(m_manifest.pieces.size());
            asset.piece_count = table.get().pieces.count;
            u32 first_block   = static_cast<u32>(m_manifest.blocks.size());
            for (const ddc::CookedPiece& piece : table.get().pieces) {
                m_manifest.pieces.push_back(
                    {.package = 0, .first_block = first_block, .block_count = piece.block_count, .size = piece.size}
                );
                first_block += piece.block_count;
            }

            for (const ddc::CookedBlock& block : table.get().blocks) {
                m_manifest.blocks.push_back(
                    {.offset        = m_size,
                     .checksum      = block.checksum,
                     .stored_size   = block.stored_size,
                     .original_size = block.original_size,
                     .codec         = block.codec}
                );
                m_size += block.stored_size;
            }
        }

        void PackageBuild::add_dependencies(const Input& input, asset::ManifestAssetSource& asset) {
            asset.first_dependency = static_cast<u32>(m_manifest.dependencies.size());
            asset.dependency_count = input.table.get().dependencies.count;
            for (const ddc::CookedDependency& dependency : input.table.get().dependencies) {
                const asset::AssetId id(std::bit_cast<Uuid>(dependency.id));
                const auto           it = m_indices.find(id);
                if (it == m_indices.end()) {
                    report(fmt::format("asset {} needs {}, which is missing", input.table.get_id().uuid(), id.uuid()));
                    continue;
                }

                // Dependencies are sorted by ID and so are the assets, which keeps the indices sorted.
                m_manifest.dependencies.push_back({.asset = it->second, .on_demand = dependency.on_demand});
            }
        }

        void PackageBuild::add_name(const std::string& name, asset::AssetId asset) {
            const auto it = m_indices.find(asset);
            if (it == m_indices.end()) {
                report(fmt::format("the name '{}' belongs to {}, which is missing", name, asset.uuid()));
                return;
            }

            for (const asset::ManifestNameSource& other : m_manifest.names) {
                if (StringId::from_string(other.name) == StringId::from_string(name)) {
                    report(fmt::format("the names '{}' and '{}' are equal or have the same hash", other.name, name));
                }
            }

            m_manifest.names.push_back({.name = name, .asset = it->second});
        }

        bool PackageBuild::cook_manifest(std::vector<byte>& out_block) {
            return serialization_tools::cook_object(reflection::ObjectView(m_manifest), {}, out_block, m_diagnostics);
        }

        bool PackageBuild::write(const std::string& folder, const std::string& name) {
            std::ranges::sort(m_manifest.names, {}, [](const asset::ManifestNameSource& item) {
                return StringId::from_string(item.name);
            });
            m_manifest.packages.push_back({.file = name + ".wgpak", .size = m_size});

            // The manifest contains all checksums, so its hash identifies the whole build.
            std::vector<byte> block;
            if (!cook_manifest(block)) {
                return false;
            }

            m_manifest.packages[0].fingerprint = compute_fingerprint(block);
            if (!cook_manifest(block)) {
                return false;
            }

            std::vector<byte> manifest(serialization::get_cooked_file_size(block));
            const std::string package_path  = join(folder, name + ".wgpak");
            const std::string manifest_path = join(folder, name + ".wgmanifest");
            const std::string temporary     = package_path + ".tmp";
            Status            status        = serialization::write_cooked_file(block, manifest);
            if (status) {
                status = write_package(temporary);
            }

            if (status) {
                status = m_files.rename(temporary, package_path);
            }

            if (status) {
                status = m_files.write_file(manifest_path, manifest, io::Durability::Rebuildable);
            }

            if (!status) {
                static_cast<void>(m_files.remove_file(temporary));
                report(fmt::format("cannot write '{}': {}", package_path, status));
            }

            return status.is_ok();
        }

        Status PackageBuild::write_package(const std::string& path) {
            Result<io::FileWriter> writer = m_files.open_writer(path, io::WriterMode::Create);
            WG_TRY(writer.status());
            byte header[asset::PACKAGE_HEADER_SIZE];
            asset::write_package_header({.fingerprint = m_manifest.packages[0].fingerprint}, header);
            WG_TRY(writer.value().write(header));
            for (const Input& input : m_inputs) {
                WG_TRY(copy_blocks(writer.value(), input));
            }

            return writer.value().close();
        }

        Status PackageBuild::copy_blocks(io::FileWriter& writer, const Input& input) {
            const Result<io::FileHandle> file = m_files.open(input.path);
            WG_TRY(file.status());
            Status            status;
            std::vector<byte> buffer(asset::PACKAGE_BLOCK_SIZE);
            u64               offset = input.table.get_data_offset();
            for (const ddc::CookedBlock& block : input.table.get().blocks) {
                buffer.resize(block.stored_size);
                status = m_files.read(file.value(), offset, buffer);
                if (status && compute_checksum(buffer) != block.checksum) {
                    status = StatusCode::CorruptData;
                }

                if (status) {
                    status = writer.write(buffer);
                }

                if (!status) {
                    break;
                }

                offset += block.stored_size;
            }

            m_files.close(file.value());
            return status;
        }

    } // namespace

    bool
    PackageWriter::write(io::FileSystem& files, StringView folder, StringView name, Diagnostics& diagnostics) const {
        PackageBuild build(files, diagnostics);
        build.add_assets(m_files);
        for (const Name& item : m_names) {
            build.add_name(item.name, item.asset);
        }

        return diagnostics.empty() && build.write(std::string(folder), std::string(name));
    }

} // namespace wmoge::cooking
