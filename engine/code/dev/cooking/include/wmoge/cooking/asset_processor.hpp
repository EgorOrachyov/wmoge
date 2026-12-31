// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/asset_tools/importer.hpp>
#include <wmoge/core/checksum.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>
#include <wmoge/ddc/cooked_file.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>
#include <wmoge/serialization_tools/document.hpp>

#include <map>
#include <string>
#include <vector>

namespace wmoge::cooking {

    /** @brief Everything besides the asset file that a result depends on. */
    struct AssetInputs {
        std::vector<std::string>    files{};  ///< Paths relative to the content root. Includes the import source.
        std::vector<asset::AssetId> assets{}; ///< Other assets whose cooked contents are read. They are cooked first.
    };

    /** @brief Further result of cooking an asset, with its own cache entry. */
    struct DerivedAsset {
        std::string                      kind{};         ///< Such as `hlod`.
        std::string                      key{};          ///< Stable name within owner and kind.
        const schema_tools::Description* type = nullptr; ///< Asset type of the result.
        std::vector<byte>                parameters{};   ///< Everything it needs from the file of the owner.
        AssetInputs                      inputs{};
    };

    /** @brief Return the synthetic ID of a derived asset. */
    [[nodiscard]] asset::AssetId make_derived_id(asset::AssetId owner, StringView kind, StringView key);

    /** @brief Editable contents of an asset file. */
    struct AssetView {
        asset::AssetId                         id{};
        StringView                             path{}; ///< Virtual path of the asset file.
        reflection::ObjectView                 data;
        const serialization_tools::ImportInfo* import   = nullptr; ///< Null if the asset was not imported.
        const reflection::ObjectView*          settings = nullptr; ///< Import settings, if the importer has any.
    };

    /** @brief Asset declared as an input, with its cooked data. */
    struct AssetInput {
        std::string             path{}; ///< Location of the `.wgcooked` file.
        const ddc::CookedTable* table = nullptr;
    };

    /** @brief Inputs and output of one result. Used only by the thread that runs the processor. */
    class CookContext {
    public:
        CookContext(
            io::FileSystem&                             files,
            const std::map<std::string, Fingerprint>&   file_inputs,
            const std::map<asset::AssetId, AssetInput>& asset_inputs,
            StringView                                  target,
            serialization_tools::Diagnostics&           diagnostics
        );

        /** @brief Return the target platform, such as `windows`. */
        [[nodiscard]] StringView get_target() const noexcept { return m_target; }

        /** @brief Read a declared file. Return false after reporting a failure. */
        [[nodiscard]] bool read_file(StringView location, std::vector<byte>& out_data);

        /** @brief Read description and parts of a declared asset. Return false after reporting a failure. */
        [[nodiscard]] bool read_asset(asset::AssetId id, std::vector<std::vector<byte>>& out_pieces);

        /**
         * @brief Set the description of the result and collect its references. Required once.
         * @param entities IDs of the entities in a scene, for entity references.
         */
        [[nodiscard]] bool set_description(reflection::ObjectView description, Span<const Uuid> entities = {});

        /** @brief Add the base part, then the levels from coarse to fine. */
        void add_part(std::vector<byte> part) { m_content.parts.push_back(std::move(part)); }

        void report(std::string message, std::string field = {});
        [[nodiscard]] serialization_tools::Diagnostics& get_diagnostics() noexcept { return m_diagnostics; }

        [[nodiscard]] ddc::AssetContent& get_content() noexcept { return m_content; }

    private:
        io::FileSystem&                             m_files;
        const std::map<std::string, Fingerprint>&   m_file_inputs;
        const std::map<asset::AssetId, AssetInput>& m_asset_inputs;
        StringView                                  m_target;
        serialization_tools::Diagnostics&           m_diagnostics;
        ddc::AssetContent                           m_content;
    };

    /**
     * @brief Turns the files of one asset type into cooked data. Called from several threads.
     *
     * Equal inputs must give equal results. Read nothing that was not declared, because the cache would not notice a
     * change. Each function returns false after reporting all problems.
     */
    class AssetProcessor {
    public:
        virtual ~AssetProcessor() = default;

        /** @brief Return a number that is raised whenever the output changes. */
        [[nodiscard]] virtual u32 get_version() const = 0;

        /** @brief List the inputs. The result covers the file itself and its import source automatically. */
        [[nodiscard]] virtual bool declare(
            const AssetView&                  asset,
            AssetInputs&                      out_inputs,
            std::vector<DerivedAsset>&        out_derived,
            serialization_tools::Diagnostics& diagnostics
        ) const;

        [[nodiscard]] virtual bool cook(const AssetView& asset, CookContext& context) const = 0;

        /** @brief Cook a declared derived asset. Only its parameters and inputs are available. */
        [[nodiscard]] virtual bool cook_derived(const DerivedAsset& asset, CookContext& context) const;
    };

    /** @brief Processors of the engine and all plugins, which must outlive it. */
    class ProcessorRegistry {
    public:
        /** @brief Set the processor of an asset type. Types without one use their fields as the description. */
        [[nodiscard]] bool
        add(const schema_tools::Description&  type,
            const AssetProcessor&             processor,
            serialization_tools::Diagnostics& diagnostics);

        [[nodiscard]] const AssetProcessor& get(StringView type) const noexcept;

    private:
        std::map<std::string, const AssetProcessor*, std::less<>> m_processors;
    };

} // namespace wmoge::cooking
