// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/asset_tools/asset_format.hpp>
#include <wmoge/cooking/gpu_worker.hpp>
#include <wmoge/core/checksum.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>
#include <wmoge/ddc/cooked_file.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>
#include <wmoge/serialization_tools/document.hpp>

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace wmoge::cooking {

    /** @brief Everything besides the asset file that a result depends on. */
    struct AssetInputs {
        std::vector<std::string>    files{};  ///< Paths relative to the content root. Includes the import source.
        std::vector<asset::AssetId> assets{}; ///< Other assets whose cooked contents are read. They are cooked first.
        std::vector<asset::AssetId> documents{}; ///< Other assets whose editable contents are read.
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
        StringView                             path{};           ///< Virtual path of the asset file.
        reflection::ObjectView                 data;             ///< Defaults if the type has its own file format.
        const asset_tools::AssetModel*         model  = nullptr; ///< Contents in the format of the type, if it has one.
        const serialization_tools::ImportInfo* import = nullptr; ///< Null if the asset was not imported.
        const reflection::ObjectView*          settings = nullptr; ///< Import settings, if the importer has any.
    };

    /** @brief Asset declared as an input, with its cooked data. */
    struct AssetInput {
        std::string             path{}; ///< Location of the `.wgcooked` file.
        const ddc::CookedTable* table = nullptr;
    };

    /** @brief Finds the editable contents of an asset. Returns null if it does not exist or has problems. */
    using DocumentFinder = std::function<const AssetView*(asset::AssetId id)>;

    /** @brief Collects what a result depends on. */
    class DeclareContext {
    public:
        DeclareContext(
            const DocumentFinder&             find_document,
            AssetInputs&                      inputs,
            std::vector<DerivedAsset>&        derived,
            serialization_tools::Diagnostics& diagnostics
        )
            : m_find_document(find_document),
              m_inputs(inputs),
              m_derived(derived),
              m_diagnostics(diagnostics) {}

        /** @brief Declare a file by its path relative to the content root. */
        void add_file(std::string location) { m_inputs.files.push_back(std::move(location)); }

        /** @brief Declare an asset whose cooked contents are read. */
        void add_asset(asset::AssetId id) { m_inputs.assets.push_back(id); }

        /**
         * @brief Declare an asset whose editable contents are read and return them.
         * Return null after reporting an asset that does not exist or has problems.
         */
        [[nodiscard]] const AssetView* add_document(asset::AssetId id);

        void add_derived(DerivedAsset asset) { m_derived.push_back(std::move(asset)); }

        [[nodiscard]] const AssetInputs& get_inputs() const noexcept { return m_inputs; }
        [[nodiscard]] serialization_tools::Diagnostics& get_diagnostics() noexcept { return m_diagnostics; }

    private:
        const DocumentFinder&             m_find_document;
        AssetInputs&                      m_inputs;
        std::vector<DerivedAsset>&        m_derived;
        serialization_tools::Diagnostics& m_diagnostics;
    };

    /** @brief Inputs and output of one result. Used only by the thread that runs the processor. */
    class CookContext {
    public:
        CookContext(
            io::FileSystem&                             files,
            const std::map<std::string, Fingerprint>&   file_inputs,
            const std::map<asset::AssetId, AssetInput>& asset_inputs,
            const DocumentFinder&                       find_document,
            StringView                                  target,
            GpuWorker*                                  gpu,
            serialization_tools::Diagnostics&           diagnostics
        );

        /** @brief Return the target platform, such as `windows`. */
        [[nodiscard]] StringView get_target() const noexcept { return m_target; }

        /** @brief Read a declared file. Return false after reporting a failure. */
        [[nodiscard]] bool read_file(StringView location, std::vector<byte>& out_data);

        /** @brief Read description and parts of a declared asset. Return false after reporting a failure. */
        [[nodiscard]] bool read_asset(asset::AssetId id, std::vector<std::vector<byte>>& out_pieces);

        /** @brief Return all declared assets. The path of an input changes with its contents. */
        [[nodiscard]] const std::map<asset::AssetId, AssetInput>& get_asset_inputs() const noexcept {
            return m_asset_inputs;
        }

        /** @brief Return the editable contents of a declared asset, or null after reporting that it is not declared. */
        [[nodiscard]] const AssetView* find_document(asset::AssetId id);

        /**
         * @brief Set the description of the result and collect its references. Required once.
         * @param entities IDs of the entities in a scene, for entity references.
         */
        [[nodiscard]] bool set_description(reflection::ObjectView description, Span<const Uuid> entities = {});

        /** @brief Add a reference that the description stores in its own way. */
        void add_dependency(asset::AssetId id, StringId type, bool on_demand);

        /** @brief Add the base part, then the levels from coarse to fine. */
        void add_part(std::vector<byte> part) { m_content.parts.push_back(std::move(part)); }

        /**
         * @brief Run a task on the GPU and wait for it. Return false after reporting a missing GPU.
         * @param owner Identifies the state that is kept between tasks.
         */
        [[nodiscard]] bool run_on_gpu(const void* owner, const GpuWorker::Task& task);

        void report(std::string message, std::string field = {});
        [[nodiscard]] serialization_tools::Diagnostics& get_diagnostics() noexcept { return m_diagnostics; }

        [[nodiscard]] ddc::AssetContent& get_content() noexcept { return m_content; }

    private:
        io::FileSystem&                             m_files;
        const std::map<std::string, Fingerprint>&   m_file_inputs;
        const std::map<asset::AssetId, AssetInput>& m_asset_inputs;
        const DocumentFinder&                       m_find_document;
        StringView                                  m_target;
        GpuWorker*                                  m_gpu;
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
        [[nodiscard]] virtual bool declare(const AssetView& asset, DeclareContext& context) const;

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
