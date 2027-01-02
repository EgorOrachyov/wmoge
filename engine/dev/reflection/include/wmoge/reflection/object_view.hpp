// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>
#include <wmoge/schema_tools/description.hpp>

#include <functional>
#include <string>

namespace wmoge::reflection {

    using schema_tools::Description;
    using schema_tools::MemberDescription;
    using schema_tools::ValueDescription;
    using schema_tools::ValueKind;

    class ObjectView;

    /**
     * @brief Borrowed editable value with its type. Valid until the containing object or array changes its size.
     * Each accessor accepts only the kinds that it names.
     */
    class ValueView {
    public:
        ValueView(void* data, const ValueDescription& type) noexcept
            : m_data(data),
              m_type(&type) {}

        [[nodiscard]] const ValueDescription& type() const noexcept { return *m_type; }
        [[nodiscard]] ValueKind kind() const noexcept { return m_type->kind; }

        /** @brief Return the address of the value, or null for an element of `array<bool>`. */
        [[nodiscard]] void* data() const noexcept { return m_bits ? nullptr : m_data; }

        [[nodiscard]] bool get_bool() const noexcept;
        void set_bool(bool value) const noexcept;

        /** @brief Return the value of an integer, enum or flags. Signed values are sign-extended. */
        [[nodiscard]] u64 get_integer() const noexcept;

        /** @brief Store the low bits of a value that fits the type. */
        void set_integer(u64 value) const noexcept;

        [[nodiscard]] f64 get_float() const noexcept;
        void set_float(f64 value) const noexcept;

        /** @brief Borrow the text of a string or name. */
        [[nodiscard]] StringView get_text() const noexcept;

        /** @brief Replace the text of a string or name. Return false if it exceeds the capacity. */
        [[nodiscard]] bool set_text(StringView text) const;

        /** @brief Return the UUID of an asset or entity reference. */
        [[nodiscard]] Uuid get_id() const noexcept;
        void set_id(const Uuid& id) const noexcept;

        /** @brief Return the number of array elements, or of numbers in a math type. */
        [[nodiscard]] usize size() const noexcept;
        [[nodiscard]] ValueView element(usize index) const noexcept;

        /** @brief Add default elements to a growable array or remove some. */
        void resize(usize count) const;

        [[nodiscard]] bool has_value() const noexcept;

        /** @brief Borrow the value of an optional that has one. */
        [[nodiscard]] ValueView value() const noexcept;

        /** @brief Set an optional to a default value and borrow it. */
        ValueView emplace() const;
        void reset() const;

        [[nodiscard]] ObjectView object() const noexcept;

    private:
        void*                         m_data;
        const ValueDescription*       m_type;
        const schema_tools::ArrayOps* m_bits  = nullptr; ///< Set for an element of `array<bool>`.
        usize                         m_index = 0;
    };

    /** @brief Borrowed editable object with its type description. */
    class ObjectView {
    public:
        template<typename T>
        explicit ObjectView(T& object) noexcept
            : ObjectView(&object, schema_tools::description_of<T>()) {}

        ObjectView(void* data, const Description& type) noexcept
            : m_data(data),
              m_type(&type) {}

        [[nodiscard]] const Description& type() const noexcept { return *m_type; }
        [[nodiscard]] void* data() const noexcept { return m_data; }

        /** @brief Borrow the value of a member of this type. */
        [[nodiscard]] ValueView field(const MemberDescription& member) const noexcept;

        /** @brief Restore the defaults of all fields. */
        void reset() const;

    private:
        void*              m_data;
        const Description* m_type;
    };

    /** @brief Owns one object with the defaults of its type. */
    class OwnedObject {
    public:
        explicit OwnedObject(const Description& type);
        ~OwnedObject();

        OwnedObject(const OwnedObject&)            = delete;
        OwnedObject& operator=(const OwnedObject&) = delete;

        [[nodiscard]] ObjectView view() const noexcept { return m_view; }

    private:
        ObjectView m_view;
    };

    /** @brief Find a member by its name, or by its previous name if no member has that name. Null if unknown. */
    [[nodiscard]] const MemberDescription* find_member(const Description& type, StringView name);

    /** @brief Return the value of a named enum or flags member. */
    [[nodiscard]] u64 get_member_value(const MemberDescription& member) noexcept;

    /** @brief Compare two values of one type. Numbers are equal only if their bits are. */
    [[nodiscard]] bool is_equal(ValueView a, ValueView b) noexcept;

    /** @brief Receives a value and its position, such as `lights[2].color`. */
    using ValueVisitor = std::function<void(ValueView value, const std::string& path)>;

    /** @brief Visit all present values inside structs, arrays and optional fields. Do not resize arrays meanwhile. */
    void visit_values(ObjectView object, const ValueVisitor& visitor);

} // namespace wmoge::reflection
