#include "TypeInfo.h"

#include "TypeRegistry.h"

#include <unordered_set>
#include <utility>

namespace Ant::Reflection
{
    SceneObjectReferenceMetadata::SceneObjectReferenceMetadata(
        SceneObjectReferenceKind kind,
        bool bRequired,
        std::string expectedReflectedTypeName)
        : m_Kind(kind)
        , m_bRequired(bRequired)
        , m_ExpectedReflectedTypeName(std::move(expectedReflectedTypeName))
    {
    }

    SceneObjectReferenceMetadata SceneObjectReferenceMetadata::Actor(
        bool bRequired,
        std::string expectedReflectedTypeName)
    {
        return SceneObjectReferenceMetadata(
            SceneObjectReferenceKind::Actor,
            bRequired,
            std::move(expectedReflectedTypeName));
    }

    SceneObjectReferenceMetadata SceneObjectReferenceMetadata::Component(
        bool bRequired,
        std::string expectedReflectedTypeName)
    {
        return SceneObjectReferenceMetadata(
            SceneObjectReferenceKind::Component,
            bRequired,
            std::move(expectedReflectedTypeName));
    }

    SceneObjectReferenceKind SceneObjectReferenceMetadata::GetKind() const noexcept
    {
        return m_Kind;
    }

    SceneObjectReferenceScope SceneObjectReferenceMetadata::GetScope() const noexcept
    {
        return m_Scope;
    }

    bool SceneObjectReferenceMetadata::IsRequired() const noexcept
    {
        return m_bRequired;
    }

    const std::string& SceneObjectReferenceMetadata::GetExpectedReflectedTypeName() const noexcept
    {
        return m_ExpectedReflectedTypeName;
    }

    PropertyInfo::PropertyInfo(
        std::string name,
        PropertyValueType valueType,
        PropertyFlags flags,
        PropertyTransactionPolicy transactionPolicy,
        Getter getter,
        Setter setter,
        PropertyEditorMetadata metadata,
        ValueDomainValidator valueDomainValidator,
        ObjectValueValidator objectValueValidator,
        std::optional<SceneObjectReferenceMetadata> sceneObjectReferenceMetadata,
        PreparedWriteFactory preparedWriteFactory,
        PreparedReferenceAccessFactory preparedReferenceAccessFactory)
        : m_Name(std::move(name))
        , m_ValueType(valueType)
        , m_Flags(flags)
        , m_TransactionPolicy(transactionPolicy)
        , m_Getter(std::move(getter))
        , m_Setter(std::move(setter))
        , m_Metadata(std::move(metadata))
        , m_ValueDomainValidator(std::move(valueDomainValidator))
        , m_ObjectValueValidator(std::move(objectValueValidator))
        , m_SceneObjectReferenceMetadata(std::move(sceneObjectReferenceMetadata))
        , m_PreparedWriteFactory(std::move(preparedWriteFactory))
        , m_PreparedReferenceAccessFactory(
            std::move(preparedReferenceAccessFactory))
    {
    }

    const std::string& PropertyInfo::GetName() const noexcept
    {
        return m_Name;
    }

    PropertyValueType PropertyInfo::GetValueType() const noexcept
    {
        return m_ValueType;
    }

    PropertyFlags PropertyInfo::GetFlags() const noexcept
    {
        return m_Flags;
    }

    PropertyTransactionPolicy PropertyInfo::GetTransactionPolicy() const noexcept
    {
        return m_TransactionPolicy;
    }

    const PropertyEditorMetadata& PropertyInfo::GetMetadata() const noexcept
    {
        return m_Metadata;
    }

    const std::optional<SceneObjectReferenceMetadata>&
    PropertyInfo::GetSceneObjectReferenceMetadata() const noexcept
    {
        return m_SceneObjectReferenceMetadata;
    }

    bool PropertyInfo::HasFlag(PropertyFlags flag) const noexcept
    {
        return HasAnyFlag(m_Flags, flag);
    }

    bool PropertyInfo::HasGetter() const noexcept
    {
        return m_Getter != nullptr;
    }

    bool PropertyInfo::HasSetter() const noexcept
    {
        return m_Setter != nullptr;
    }

    bool PropertyInfo::HasPreparedStagedWrite() const noexcept
    {
        return m_PreparedWriteFactory != nullptr;
    }

    bool PropertyInfo::HasPreparedSceneObjectReferenceAccess() const noexcept
    {
        return m_PreparedReferenceAccessFactory != nullptr;
    }

    bool PropertyInfo::HasPreparedSceneObjectReferencePatch() const noexcept
    {
        return m_bPreparedReferenceHasPatch;
    }

    PropertyValidationResult PropertyInfo::ValidateValueDomain(
        const PropertyValue& value) const
    {
        if (value.GetType() != m_ValueType)
        {
            return PropertyValidationResult::Failure(
                "property '" + m_Name + "' value type mismatch");
        }

        if (m_ValueType == PropertyValueType::SceneObjectReference)
        {
            if (!m_SceneObjectReferenceMetadata.has_value())
            {
                return PropertyValidationResult::Failure(
                    "property '" + m_Name + "' has no scene object reference metadata");
            }
            if (m_SceneObjectReferenceMetadata->IsRequired()
                && !value.AsSceneObjectReference().m_Id.IsValid())
            {
                return PropertyValidationResult::Failure(
                    "property '" + m_Name + "' requires a non-null scene object reference");
            }
        }

        if (m_ValueDomainValidator != nullptr)
        {
            return m_ValueDomainValidator(value);
        }
        return PropertyValidationResult::Success();
    }

    PropertyValidationResult PropertyInfo::ValidateValue(
        const void* object,
        const PropertyValue& value) const
    {
        PropertyValidationResult result = ValidateValueDomain(value);
        if (!result.m_bSuccess)
        {
            return result;
        }
        if (m_ObjectValueValidator != nullptr)
        {
            return m_ObjectValueValidator(object, value);
        }
        return PropertyValidationResult::Success();
    }

    PropertyAccessResult PropertyInfo::GetValue(const void* object) const
    {
        if (m_Getter == nullptr)
        {
            return PropertyAccessResult::Failure("property '" + m_Name + "' has no getter");
        }

        PropertyAccessResult result = m_Getter(object);
        if (result.m_bSuccess && result.m_Value.GetType() != m_ValueType)
        {
            return PropertyAccessResult::Failure(
                "property '" + m_Name + "' getter returned a mismatched value type");
        }
        return result;
    }

    PropertyAccessResult PropertyInfo::SetValue(void* object, const PropertyValue& value) const
    {
        if (HasFlag(PropertyFlags::ReadOnly) || m_Setter == nullptr)
        {
            return PropertyAccessResult::Failure("property '" + m_Name + "' is read-only");
        }

        const PropertyValidationResult validation = ValidateValue(object, value);
        if (!validation.m_bSuccess)
        {
            return PropertyAccessResult::Failure(validation.m_Message);
        }

        return m_Setter(object, value);
    }

    Ant::Result<PreparedPropertyWrite, PropertyValidationResult>
    PropertyInfo::PrepareStagedWrite(
        void* exactTarget,
        const FrozenPropertyIdentity& propertyIdentity,
        PropertyValue value) const
    {
        using Result = Ant::Result<
            PreparedPropertyWrite,
            PropertyValidationResult>;
        if (exactTarget == nullptr || HasFlag(PropertyFlags::ReadOnly)
            || m_Setter == nullptr || m_PreparedWriteFactory == nullptr)
        {
            return Result::Failure(PropertyValidationResult::Failure(
                "property '" + m_Name + "' has no staged write access"));
        }
        if (propertyIdentity.GetCanonicalPropertyPath() != m_Name
            || propertyIdentity.GetValueType() != m_ValueType
            || propertyIdentity.GetTransactionPolicy() != m_TransactionPolicy)
        {
            return Result::Failure(PropertyValidationResult::Failure(
                "frozen property identity mismatch"));
        }

        PropertyAccessResult current = GetValue(exactTarget);
        if (!current.m_bSuccess)
        {
            return Result::Failure(PropertyValidationResult::Failure(
                current.m_Message));
        }
        PropertyValidationResult validation = ValidateValue(exactTarget, value);
        if (!validation.m_bSuccess)
        {
            return Result::Failure(std::move(validation));
        }
        if (current.m_Value.IsSemanticallyEqual(value))
        {
            return Result::Success(PreparedPropertyWrite::NoOp());
        }
        return m_PreparedWriteFactory(
            exactTarget,
            propertyIdentity,
            current.m_Value,
            value);
    }

    Ant::Result<
        PreparedSceneObjectReferenceAccess,
        PropertyValidationResult>
    PropertyInfo::PrepareSceneObjectReferenceAccess(
        void* exactOwner,
        const FrozenPropertyIdentity& propertyIdentity,
        Ant::Scene::SceneObjectId expectedTarget) const
    {
        using Result = Ant::Result<
            PreparedSceneObjectReferenceAccess,
            PropertyValidationResult>;
        if (exactOwner == nullptr
            || m_ValueType != PropertyValueType::SceneObjectReference
            || !m_SceneObjectReferenceMetadata.has_value()
            || m_PreparedReferenceAccessFactory == nullptr)
        {
            return Result::Failure(PropertyValidationResult::Failure(
                "property '" + m_Name
                + "' has no prepared scene object reference access"));
        }
        if (propertyIdentity.GetCanonicalPropertyPath() != m_Name
            || propertyIdentity.GetValueType() != m_ValueType
            || propertyIdentity.GetTransactionPolicy() != m_TransactionPolicy)
        {
            return Result::Failure(PropertyValidationResult::Failure(
                "frozen property identity mismatch"));
        }
        const PropertyAccessResult current = GetValue(exactOwner);
        if (!current.m_bSuccess
            || current.m_Value.GetType()
                != PropertyValueType::SceneObjectReference
            || current.m_Value.AsSceneObjectReference().m_Id
                != expectedTarget)
        {
            return Result::Failure(PropertyValidationResult::Failure(
                "scene object reference getter diverged"));
        }
        PropertyValidationResult validation = ValidateValue(
            exactOwner,
            current.m_Value);
        if (!validation.m_bSuccess)
        {
            return Result::Failure(std::move(validation));
        }
        return m_PreparedReferenceAccessFactory(
            exactOwner,
            propertyIdentity,
            expectedTarget);
    }

    TypeInfo::TypeInfo(
        TypeId id,
        std::string name,
        std::string category,
        std::size_t size)
        : m_Id(id)
        , m_Name(std::move(name))
        , m_Category(std::move(category))
        , m_Size(size)
    {
    }

    TypeId TypeInfo::GetId() const noexcept
    {
        return m_Id;
    }

    const std::string& TypeInfo::GetName() const noexcept
    {
        return m_Name;
    }

    const std::string& TypeInfo::GetCategory() const noexcept
    {
        return m_Category;
    }

    std::size_t TypeInfo::GetSize() const noexcept
    {
        return m_Size;
    }

    SchemaFingerprint TypeInfo::GetSchemaFingerprint() const noexcept
    {
        return m_SchemaFingerprint;
    }

    void TypeInfo::SetBaseType(TypeId baseType, std::string baseTypeName)
    {
        m_BaseType = baseType;
        m_BaseTypeName = std::move(baseTypeName);
    }

    std::optional<TypeId> TypeInfo::GetBaseType() const noexcept
    {
        return m_BaseType;
    }

    const std::string& TypeInfo::GetBaseTypeName() const noexcept
    {
        return m_BaseTypeName;
    }

    void TypeInfo::SetConstructible(bool bConstructible) noexcept
    {
        m_bConstructible = bConstructible;
    }

    bool TypeInfo::IsConstructible() const noexcept
    {
        return m_bConstructible;
    }

    void TypeInfo::AddProperty(PropertyInfo property)
    {
        m_Properties.emplace_back(std::move(property));
    }

    void TypeInfo::AddFunction(FunctionInfo function)
    {
        m_Functions.emplace_back(std::move(function));
    }

    const std::vector<PropertyInfo>& TypeInfo::GetProperties() const noexcept
    {
        return m_Properties;
    }

    const std::vector<FunctionInfo>& TypeInfo::GetFunctions() const noexcept
    {
        return m_Functions;
    }

    const PropertyInfo* TypeInfo::FindProperty(const std::string& name) const noexcept
    {
        for (const PropertyInfo& property : m_Properties)
        {
            if (property.GetName() == name)
            {
                return &property;
            }
        }

        return nullptr;
    }

    const FunctionInfo* TypeInfo::FindFunction(const std::string& name) const noexcept
    {
        for (const FunctionInfo& function : m_Functions)
        {
            if (function.GetName() == name)
            {
                return &function;
            }
        }

        return nullptr;
    }

    const PropertyInfo* TypeInfo::FindPropertyRecursive(
        const TypeRegistry& registry,
        const std::string& name) const
    {
        std::unordered_set<const TypeInfo*> visited;
        const TypeInfo* currentType = this;
        while (currentType != nullptr && visited.insert(currentType).second)
        {
            if (const PropertyInfo* property = currentType->FindProperty(name))
            {
                return property;
            }
            currentType = currentType->m_BaseType.has_value()
                ? registry.FindType(*currentType->m_BaseType)
                : nullptr;
        }

        return nullptr;
    }

    const FunctionInfo* TypeInfo::FindFunctionRecursive(
        const TypeRegistry& registry,
        const std::string& name) const
    {
        std::unordered_set<const TypeInfo*> visited;
        const TypeInfo* currentType = this;
        while (currentType != nullptr && visited.insert(currentType).second)
        {
            if (const FunctionInfo* function = currentType->FindFunction(name))
            {
                return function;
            }
            currentType = currentType->m_BaseType.has_value()
                ? registry.FindType(*currentType->m_BaseType)
                : nullptr;
        }

        return nullptr;
    }
}
