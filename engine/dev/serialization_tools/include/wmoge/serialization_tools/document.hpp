// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <memory>
#include <optional>
#include <string>

namespace wmoge::yaml {

    struct Node;

} // namespace wmoge::yaml

namespace wmoge::serialization_tools {

    /** @brief Version of the editable file format. */
    inline constexpr u32 DOCUMENT_VERSION = 1;

    /** @brief Origin of an imported asset. */
    struct ImportInfo {
        std::string importer{};
        std::string source{}; ///< Path relative to the content root.
        std::string part{};   ///< Object inside the source. Empty if the source has only one.
    };

    /** @brief Parsed YAML or JSON file with one editable object. */
    class Document {
    public:
        Document() noexcept;
        ~Document();

        Document(const Document&)            = delete;
        Document& operator=(const Document&) = delete;

        /**
         * @brief Parse the text of a file and check its header. Return false if there was any problem.
         * `read` still reports the problems of the fields unless the text itself is invalid.
         */
        [[nodiscard]] bool parse(const std::string& file, const std::string& text, Diagnostics& diagnostics);

        /** @brief Return the full schema name of the object. */
        [[nodiscard]] const std::string& type() const noexcept { return m_type; }

        /** @brief Return the ID of an asset, or null for plain structs. */
        [[nodiscard]] Uuid id() const noexcept { return m_id; }

        /** @brief Return the origin of an imported asset, or null for others. */
        [[nodiscard]] const ImportInfo* import_info() const noexcept { return m_import ? &*m_import : nullptr; }

        /** @brief Return whether the file has fields edited in the engine. */
        [[nodiscard]] bool has_data() const noexcept;

        /** @brief Return the `data` section for types with their own file format, or null. */
        [[nodiscard]] const yaml::Node* data() const noexcept;

        /**
         * @brief Reset an object to its defaults, read all fields of the file and validate the result.
         * Continues after problems and keeps the default of each invalid field. Return false if there was any problem.
         */
        bool read(reflection::ObjectView object, Diagnostics& diagnostics) const;

        /** @brief Read the import settings like `read` does for the object. */
        bool read_import_settings(reflection::ObjectView settings, Diagnostics& diagnostics) const;

    private:
        void parse_import(const yaml::Node& node, Diagnostics& diagnostics);

    private:
        std::unique_ptr<yaml::Node> m_root;
        std::string                 m_type;
        Uuid                        m_id;
        std::optional<ImportInfo>   m_import;
    };

    /** @brief What happens to fields that a node does not contain. */
    enum class ReadMode : u8 {
        Replace, ///< They get their defaults.
        Merge,   ///< They stay unchanged. Structs are merged and arrays replaced.
    };

    /**
     * @brief Read the fields of an object from a part of a file. Return false after reporting all problems.
     * @param path Position of the node inside the file, for messages.
     */
    [[nodiscard]] bool read_fields(
        const yaml::Node&      node,
        const std::string&     path,
        reflection::ObjectView object,
        ReadMode               mode,
        Diagnostics&           diagnostics
    );

    /** @brief Write the fields of an object that differ from their defaults to a part of a file. */
    [[nodiscard]] bool write_fields(reflection::ObjectView object, yaml::Node& out_node, Diagnostics& diagnostics);

    /** @brief Read a file that has only the fields of an object, without a header. */
    [[nodiscard]] bool read_plain_document(
        const std::string&     file,
        const std::string&     text,
        reflection::ObjectView object,
        Diagnostics&           diagnostics
    );

    enum class TextFormat : u8 {
        Yaml,
        Json,
    };

    /** @brief Sections of a file to write. */
    struct DocumentContent {
        StringView                    type;
        Uuid                          id{}; ///< Null for plain structs.
        const ImportInfo*             import   = nullptr;
        const reflection::ObjectView* settings = nullptr; ///< Import settings, if the importer has any.
        const reflection::ObjectView* data     = nullptr; ///< Omitted for assets without edited fields.
        const yaml::Node* data_node            = nullptr; ///< Used instead of an object by types with their own format.
    };

    /** @brief Write a file with the given sections. */
    [[nodiscard]] bool
    write_document(const DocumentContent& content, TextFormat format, std::string& out_text, Diagnostics& diagnostics);

    /**
     * @brief Write the fields that differ from their defaults in schema order.
     * Assets need an ID and other types have none. Return false without output if a value has no text form.
     */
    [[nodiscard]] bool write_document(
        reflection::ObjectView object,
        const Uuid&            id,
        TextFormat             format,
        std::string&           out_text,
        Diagnostics&           diagnostics
    );

} // namespace wmoge::serialization_tools
