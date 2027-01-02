// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset_tools/asset_type_registry.hpp>
#include <wmoge/asset_tools/content_index.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <memory>
#include <string>
#include <vector>

namespace wmoge::asset_tools {

    /** @brief Object found in a source file. It becomes one asset. */
    struct ImportedPart {
        std::string                              part{}; ///< Stable name inside the source. Empty for the only object.
        std::string                              name{}; ///< Suggested file name without an extension.
        std::string                              type{}; ///< Full schema name of the asset type.
        std::shared_ptr<reflection::OwnedObject> data{}; ///< Initial fields for editing, if the type has any.
    };

    /** @brief Creates assets from one kind of source file. Converts nothing, because cooking reads the source again. */
    class Importer {
    public:
        virtual ~Importer() = default;

        /** @brief Return the permanent name stored in asset files, such as `wmoge.texture`. */
        [[nodiscard]] virtual StringView get_name() const = 0;

        /** @brief Return the type of the import settings, or null if there are none. */
        [[nodiscard]] virtual const schema_tools::Description* get_settings_type() const { return nullptr; }

        /** @brief Return whether the importer reads files with this extension, given in lowercase. */
        [[nodiscard]] virtual bool can_import(StringView extension) const = 0;

        /** @brief Validate a source and list its objects. Return false after reporting all problems. */
        [[nodiscard]] virtual bool inspect(
            Span<const byte>                  source,
            StringView                        file_name,
            std::vector<ImportedPart>&        out_parts,
            serialization_tools::Diagnostics& diagnostics
        ) const = 0;
    };

    /** @brief Importers of the engine and all plugins, which must outlive it. */
    class ImporterRegistry {
    public:
        /** @brief Return false and report a name that is already registered. */
        [[nodiscard]] bool add(const Importer& importer, serialization_tools::Diagnostics& diagnostics);

        [[nodiscard]] const Importer* find(StringView name) const noexcept;

        /** @brief Return the first importer for this extension, or null. */
        [[nodiscard]] const Importer* find_extension(StringView extension) const noexcept;

    private:
        std::vector<const Importer*> m_importers;
    };

    struct ImportRequest {
        std::string                   root{};             ///< Name of the content root.
        std::string                   source{};           ///< Path of the source relative to the root.
        std::string                   folder{};           ///< Folder below `assets/` for new files.
        std::string                   importer{};         ///< Empty selects one by the extension.
        const reflection::ObjectView* settings = nullptr; ///< Settings of new assets. Null uses the defaults.
    };

    /** @brief Paths of the affected asset files. */
    struct ImportResult {
        std::vector<std::string> created{};
        std::vector<std::string> kept{};    ///< Files from earlier imports, which stay unchanged.
        std::vector<std::string> missing{}; ///< Files whose part no longer exists in the source.
    };

    /**
     * @brief Create asset files for all objects of a source that have none yet.
     * The index must be current. Scan it again afterwards. Return false after reporting all problems.
     */
    [[nodiscard]] bool import_source(
        io::FileSystem&                   files,
        const AssetTypeRegistry&          types,
        const ImporterRegistry&           importers,
        const ContentIndex&               index,
        const ImportRequest&              request,
        ImportResult&                     out_result,
        serialization_tools::Diagnostics& diagnostics
    );

} // namespace wmoge::asset_tools
