// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/cooking/asset_processor.hpp>

#include <wmoge/asset_tools/asset_file.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/reflection/asset_refs.hpp>
#include <wmoge/reflection/key_builder.hpp>
#include <wmoge/serialization_tools/cooking.hpp>

#include <bit>

namespace wmoge::cooking {

    namespace {

        /** @brief Uses the fields of the asset file as the description. */
        class DataProcessor final : public AssetProcessor {
        public:
            [[nodiscard]] u32 get_version() const override { return 1; }

            [[nodiscard]] bool cook(const AssetView& asset, CookContext& context) const override {
                return context.set_description(asset.data);
            }
        };

    } // namespace

    asset::AssetId make_derived_id(asset::AssetId owner, StringView kind, StringView key) {
        reflection::KeyBuilder builder;
        builder.add(std::bit_cast<Fingerprint>(owner.uuid()));
        builder.add(kind);
        builder.add(key);
        Uuid id = std::bit_cast<Uuid>(builder.finish());

        // Version 8 of RFC 9562, which random IDs never use.
        id.bytes[6] = static_cast<u8>((id.bytes[6] & 0x0F) | 0x80);
        id.bytes[8] = static_cast<u8>((id.bytes[8] & 0x3F) | 0x80);
        return asset::AssetId(id);
    }

    const AssetView* DeclareContext::add_document(asset::AssetId id) {
        m_inputs.documents.push_back(id);
        const AssetView* const document = m_find_document(id);
        if (!document) {
            m_diagnostics.add(0, {}, fmt::format("the asset {} does not exist or has problems", id.uuid()));
        }

        return document;
    }

    CookContext::CookContext(
        io::FileSystem&                             files,
        const std::map<std::string, Fingerprint>&   file_inputs,
        const std::map<asset::AssetId, AssetInput>& asset_inputs,
        const DocumentFinder&                       find_document,
        StringView                                  target,
        GpuWorker*                                  gpu,
        serialization_tools::Diagnostics&           diagnostics
    )
        : m_files(files),
          m_file_inputs(file_inputs),
          m_asset_inputs(asset_inputs),
          m_find_document(find_document),
          m_target(target),
          m_gpu(gpu),
          m_diagnostics(diagnostics) {}

    bool CookContext::read_file(StringView location, std::vector<byte>& out_data) {
        const std::string path = asset_tools::resolve_path(m_diagnostics.file, location);
        const auto        it   = m_file_inputs.find(path);
        if (it == m_file_inputs.end()) {
            report("the processor reads '" + path + "' without declaring it");
            return false;
        }

        if (const Status status = asset_tools::read_file(m_files, path, out_data); !status) {
            report(fmt::format("cannot read '{}': {}", path, status));
            return false;
        }

        // The key was computed from the earlier contents, so another result must not be stored under it.
        if (compute_fingerprint(out_data) != it->second) {
            report("'" + path + "' changed while it was cooked. Cook again");
            return false;
        }

        return true;
    }

    bool CookContext::read_asset(asset::AssetId id, std::vector<std::vector<byte>>& out_pieces) {
        const auto it = m_asset_inputs.find(id);
        if (it == m_asset_inputs.end()) {
            report(fmt::format("the processor reads the asset {} without declaring it", id.uuid()));
            return false;
        }

        if (const Status status = it->second.table->read_pieces(m_files, it->second.path, out_pieces); !status) {
            report(fmt::format("cannot read '{}': {}", it->second.path, status));
            return false;
        }

        return true;
    }

    bool CookContext::set_description(reflection::ObjectView description, Span<const Uuid> entities) {
        WG_VERIFY(m_content.description.empty());
        if (!serialization_tools::cook_object(description, entities, m_content.description, m_diagnostics)) {
            return false;
        }

        m_content.type = std::string(description.type().name);
        for (const reflection::AssetRef& reference : reflection::collect_asset_refs(description)) {
            if (!reference.editor_only) {
                add_dependency(asset::AssetId(reference.id), reference.type, reference.on_demand);
            }
        }

        return true;
    }

    const AssetView* CookContext::find_document(asset::AssetId id) {
        const AssetView* const document = m_find_document(id);
        if (!document) {
            report(fmt::format("the processor reads the file of {} without declaring it", id.uuid()));
        }

        return document;
    }

    void CookContext::add_dependency(asset::AssetId id, StringId type, bool on_demand) {
        for (ddc::AssetDependency& dependency : m_content.dependencies) {
            if (dependency.id == id && dependency.type == type) {
                dependency.on_demand = dependency.on_demand && on_demand;
                return;
            }
        }

        m_content.dependencies.push_back({.id = id, .type = type, .on_demand = on_demand});
    }

    bool CookContext::run_on_gpu(const void* owner, const GpuWorker::Task& task) {
        std::string error = "this program offers none";
        if (!m_gpu || !m_gpu->run(owner, task, error)) {
            report("the result is not in the cache and needs a GPU: " + error);
            return false;
        }

        return true;
    }

    void CookContext::report(std::string message, std::string field) {
        m_diagnostics.add(0, std::move(field), std::move(message));
    }

    bool AssetProcessor::declare(const AssetView&, DeclareContext&) const {
        return true;
    }

    bool AssetProcessor::cook_derived(const DerivedAsset& asset, CookContext& context) const {
        context.report("the processor cannot cook the derived asset '" + asset.kind + "'");
        return false;
    }

    bool ProcessorRegistry::add(
        const schema_tools::Description&  type,
        const AssetProcessor&             processor,
        serialization_tools::Diagnostics& diagnostics
    ) {
        if (!m_processors.emplace(std::string(type.name), &processor).second) {
            diagnostics.add(0, {}, "the asset type " + std::string(type.name) + " has two processors");
            return false;
        }

        return true;
    }

    const AssetProcessor& ProcessorRegistry::get(StringView type) const noexcept {
        static const DataProcessor DATA_PROCESSOR;
        const auto                 it = m_processors.find(type);
        return it != m_processors.end() ? *it->second : DATA_PROCESSOR;
    }

} // namespace wmoge::cooking
