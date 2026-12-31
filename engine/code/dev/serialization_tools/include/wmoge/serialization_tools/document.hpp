// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <memory>
#include <string>

namespace wmoge::yaml {

    struct Node;

} // namespace wmoge::yaml

namespace wmoge::serialization_tools {

    /** @brief Version of the editable file format. */
    inline constexpr u32 DOCUMENT_VERSION = 1;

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

        /**
         * @brief Reset an object to its defaults, read all fields of the file and validate the result.
         * Continues after problems and keeps the default of each invalid field. Return false if there was any problem.
         */
        bool read(reflection::ObjectView object, Diagnostics& diagnostics) const;

    private:
        std::unique_ptr<yaml::Node> m_root;
        std::string                 m_type;
        Uuid                        m_id;
    };

    enum class TextFormat : u8 {
        Yaml,
        Json,
    };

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
