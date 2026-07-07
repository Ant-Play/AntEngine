#pragma once

#include "PropertyFlags.h"
#include "PropertyValue.h"

#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace Ant::Reflection
{
    struct PropertyEditorMetadata
    {
        std::string m_DisplayName;
        std::string m_Category;
        std::optional<double> m_MinValue;
        std::optional<double> m_MaxValue;
    };

    struct PropertyAccessResult
    {
        bool m_bSuccess = false;
        PropertyValue m_Value;
        std::string m_Message;

        static PropertyAccessResult Success(PropertyValue value = PropertyValue::None())
        {
            return PropertyAccessResult{
                .m_bSuccess = true,
                .m_Value = std::move(value),
            };
        }

        static PropertyAccessResult Failure(std::string message)
        {
            return PropertyAccessResult{
                .m_bSuccess = false,
                .m_Message = std::move(message),
            };
        }
    };

    class PropertyInfo final
    {
    public:
        using Getter = std::function<PropertyAccessResult(const void*)>;
        using Setter = std::function<PropertyAccessResult(void*, const PropertyValue&)>;

        PropertyInfo(
            std::string name,
            PropertyValueType valueType,
            PropertyFlags flags,
            Getter getter,
            Setter setter,
            PropertyEditorMetadata metadata);

        template <typename TObject, typename TValue, typename TGetter, typename TSetter>
        static PropertyInfo Create(
            std::string name,
            PropertyValueType valueType,
            PropertyFlags flags,
            TGetter&& getter,
            TSetter&& setter,
            PropertyEditorMetadata metadata)
        {
            return PropertyInfo(
                std::move(name),
                valueType,
                flags,
                [getter = std::forward<TGetter>(getter)](const void* object)
                {
                    if constexpr (!PropertyValueTraits<TValue>::Supported)
                    {
                        return PropertyAccessResult::Failure("unsupported reflected property value type");
                    }
                    else
                    {
                        const auto& typedObject = *static_cast<const TObject*>(object);
                        return PropertyAccessResult::Success(PropertyValueTraits<TValue>::ToValue(getter(typedObject)));
                    }
                },
                [setter = std::forward<TSetter>(setter)](void* object, const PropertyValue& value)
                {
                    if constexpr (!PropertyValueTraits<TValue>::Supported)
                    {
                        return PropertyAccessResult::Failure("unsupported reflected property value type");
                    }
                    else
                    {
                        auto& typedObject = *static_cast<TObject*>(object);
                        try
                        {
                            setter(typedObject, PropertyValueTraits<TValue>::FromValue(value));
                        }
                        catch (const std::bad_variant_access&)
                        {
                            return PropertyAccessResult::Failure("property value type mismatch");
                        }
                        return PropertyAccessResult::Success();
                    }
                },
                std::move(metadata));
        }

        template <typename TObject, typename TValue, typename TGetter>
        static PropertyInfo CreateReadOnly(
            std::string name,
            PropertyValueType valueType,
            PropertyFlags flags,
            TGetter&& getter,
            PropertyEditorMetadata metadata)
        {
            return PropertyInfo(
                std::move(name),
                valueType,
                flags | PropertyFlags::ReadOnly,
                [getter = std::forward<TGetter>(getter)](const void* object)
                {
                    if constexpr (!PropertyValueTraits<TValue>::Supported)
                    {
                        return PropertyAccessResult::Failure("unsupported reflected property value type");
                    }
                    else
                    {
                        const auto& typedObject = *static_cast<const TObject*>(object);
                        return PropertyAccessResult::Success(PropertyValueTraits<TValue>::ToValue(getter(typedObject)));
                    }
                },
                {},
                std::move(metadata));
        }

        [[nodiscard]] const std::string& GetName() const noexcept;
        [[nodiscard]] PropertyValueType GetValueType() const noexcept;
        [[nodiscard]] PropertyFlags GetFlags() const noexcept;
        [[nodiscard]] const PropertyEditorMetadata& GetMetadata() const noexcept;
        [[nodiscard]] bool HasFlag(PropertyFlags flag) const noexcept;
        [[nodiscard]] PropertyAccessResult GetValue(const void* object) const;
        [[nodiscard]] PropertyAccessResult SetValue(void* object, const PropertyValue& value) const;

    private:
        std::string m_Name;
        PropertyValueType m_ValueType = PropertyValueType::Unsupported;
        PropertyFlags m_Flags = PropertyFlags::None;
        Getter m_Getter;
        Setter m_Setter;
        PropertyEditorMetadata m_Metadata;
    };
}
