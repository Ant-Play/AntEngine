#include "TypeRegistry.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <stdexcept>
#include <utility>

namespace Ant::Reflection
{
    class FrozenPropertyIdentity::State final
    {
    public:
        State(
            const std::string& declaringTypeName,
            const std::string& canonicalPropertyPath,
            PropertyValueType valueType,
            PropertyTransactionPolicy transactionPolicy,
            SchemaFingerprint declaringTypeFingerprint)
            : m_DeclaringTypeName(declaringTypeName)
            , m_CanonicalPropertyPath(canonicalPropertyPath)
            , m_ValueType(valueType)
            , m_TransactionPolicy(transactionPolicy)
            , m_DeclaringTypeFingerprint(declaringTypeFingerprint)
        {
        }

        std::string m_DeclaringTypeName;
        std::string m_CanonicalPropertyPath;
        PropertyValueType m_ValueType = PropertyValueType::Unsupported;
        PropertyTransactionPolicy m_TransactionPolicy =
            PropertyTransactionPolicy::NotTransactional;
        SchemaFingerprint m_DeclaringTypeFingerprint;
    };

    namespace
    {
        const std::string g_EmptyFrozenPropertyIdentityString(
            std::size_t{0},
            '\0');
    }

    FrozenPropertyIdentity::FrozenPropertyIdentity(
        const std::string& declaringTypeName,
        const std::string& canonicalPropertyPath,
        PropertyValueType valueType,
        PropertyTransactionPolicy transactionPolicy,
        SchemaFingerprint declaringTypeFingerprint)
        : m_State(Ant::MakeUnique<State>(
            declaringTypeName,
            canonicalPropertyPath,
            valueType,
            transactionPolicy,
            declaringTypeFingerprint))
    {
    }

    FrozenPropertyIdentity::FrozenPropertyIdentity(
        const FrozenPropertyIdentity& other)
        : m_State(other.m_State != nullptr
            ? Ant::MakeUnique<State>(*other.m_State)
            : nullptr)
    {
    }

    FrozenPropertyIdentity& FrozenPropertyIdentity::operator=(
        const FrozenPropertyIdentity& other)
    {
        if (this != &other)
        {
            Ant::UniquePtr<State> replacement = other.m_State != nullptr
                ? Ant::MakeUnique<State>(*other.m_State)
                : nullptr;
            m_State = std::move(replacement);
        }
        return *this;
    }

    FrozenPropertyIdentity::FrozenPropertyIdentity(
        FrozenPropertyIdentity&& other) noexcept = default;

    FrozenPropertyIdentity& FrozenPropertyIdentity::operator=(
        FrozenPropertyIdentity&& other) noexcept = default;

    FrozenPropertyIdentity::~FrozenPropertyIdentity() noexcept = default;

    const std::string& FrozenPropertyIdentity::GetDeclaringTypeName() const noexcept
    {
        return m_State != nullptr
            ? m_State->m_DeclaringTypeName
            : g_EmptyFrozenPropertyIdentityString;
    }

    const std::string& FrozenPropertyIdentity::GetCanonicalPropertyPath() const noexcept
    {
        return m_State != nullptr
            ? m_State->m_CanonicalPropertyPath
            : g_EmptyFrozenPropertyIdentityString;
    }

    PropertyValueType FrozenPropertyIdentity::GetValueType() const noexcept
    {
        return m_State != nullptr
            ? m_State->m_ValueType
            : PropertyValueType::Unsupported;
    }

    PropertyTransactionPolicy FrozenPropertyIdentity::GetTransactionPolicy() const noexcept
    {
        return m_State != nullptr
            ? m_State->m_TransactionPolicy
            : PropertyTransactionPolicy::NotTransactional;
    }

    SchemaFingerprint FrozenPropertyIdentity::GetDeclaringTypeFingerprint() const noexcept
    {
        return m_State != nullptr
            ? m_State->m_DeclaringTypeFingerprint
            : SchemaFingerprint{};
    }

    namespace
    {
        constexpr std::uint64_t FnvOffsetBasis = 14695981039346656037ull;
        constexpr std::uint64_t FnvPrime = 1099511628211ull;

        class SchemaFingerprintBuilder final
        {
        public:
            explicit SchemaFingerprintBuilder(std::uint8_t schemaKind)
            {
                AppendDomainPrefix(m_Lane0, "AntReflectionSchemaV1:L0");
                AppendDomainPrefix(m_Lane1, "AntReflectionSchemaV1:L1");
                AppendU8(schemaKind);
            }

            void AppendU8(std::uint8_t value) noexcept
            {
                AppendByte(m_Lane0, value);
                AppendByte(m_Lane1, value);
            }

            void AppendU32(std::uint32_t value) noexcept
            {
                for (std::uint32_t shift = 0; shift < 32u; shift += 8u)
                {
                    AppendU8(static_cast<std::uint8_t>((value >> shift) & 0xffu));
                }
            }

            void AppendU64(std::uint64_t value) noexcept
            {
                for (std::uint32_t shift = 0; shift < 64u; shift += 8u)
                {
                    AppendU8(static_cast<std::uint8_t>((value >> shift) & 0xffu));
                }
            }

            void AppendString(const std::string& value)
            {
                if (value.size() > std::numeric_limits<std::uint32_t>::max())
                {
                    throw std::length_error("reflection schema string exceeds uint32 encoding");
                }
                AppendU32(static_cast<std::uint32_t>(value.size()));
                for (const unsigned char byte : value)
                {
                    AppendU8(byte);
                }
            }

            [[nodiscard]] SchemaFingerprint Finish() const noexcept
            {
                return SchemaFingerprint::NormalizeComputedForTesting(m_Lane0, m_Lane1);
            }

        private:
            static void AppendByte(std::uint64_t& hash, std::uint8_t value) noexcept
            {
                hash ^= value;
                hash *= FnvPrime;
            }

            static void AppendDomainPrefix(std::uint64_t& hash, const char* prefix) noexcept
            {
                for (const char* current = prefix; *current != '\0'; ++current)
                {
                    AppendByte(hash, static_cast<std::uint8_t>(*current));
                }
            }

            std::uint64_t m_Lane0 = FnvOffsetBasis;
            std::uint64_t m_Lane1 = FnvOffsetBasis;
        };

        constexpr PropertyFlags FingerprintedPropertyFlags =
            PropertyFlags::Editable
            | PropertyFlags::Serializable
            | PropertyFlags::Transient
            | PropertyFlags::DefaultIfMissing
            | PropertyFlags::ReadOnly;

        bool IsSupportedPropertyDescriptorType(PropertyValueType valueType) noexcept
        {
            switch (valueType)
            {
            case PropertyValueType::Bool:
            case PropertyValueType::Int64:
            case PropertyValueType::UInt64:
            case PropertyValueType::Float:
            case PropertyValueType::Double:
            case PropertyValueType::String:
            case PropertyValueType::Vector2:
            case PropertyValueType::Vector3:
            case PropertyValueType::Quaternion:
            case PropertyValueType::Transform:
            case PropertyValueType::LinearColor:
            case PropertyValueType::AssetReference:
            case PropertyValueType::SceneObjectReference:
                return true;
            case PropertyValueType::None:
            case PropertyValueType::Unsupported:
            default:
                return false;
            }
        }

        bool IsKnownTransactionPolicy(PropertyTransactionPolicy policy) noexcept
        {
            switch (policy)
            {
            case PropertyTransactionPolicy::NotTransactional:
            case PropertyTransactionPolicy::AutomaticValue:
            case PropertyTransactionPolicy::CustomChange:
                return true;
            default:
                return false;
            }
        }

        RegistrationResult ValidateLocalPropertyDescriptors(const TypeInfo& type)
        {
            const std::vector<PropertyInfo>& properties = type.GetProperties();
            for (std::size_t propertyIndex = 0; propertyIndex < properties.size(); ++propertyIndex)
            {
                const PropertyInfo& property = properties[propertyIndex];
                for (std::size_t earlierIndex = 0; earlierIndex < propertyIndex; ++earlierIndex)
                {
                    if (properties[earlierIndex].GetName() == property.GetName())
                    {
                        return RegistrationResult::Failure(
                            "type '" + type.GetName() + "' has duplicate local property '"
                            + property.GetName() + "'");
                    }
                }

                if (!IsSupportedPropertyDescriptorType(property.GetValueType()))
                {
                    return RegistrationResult::Failure(
                        "property '" + type.GetName() + "." + property.GetName()
                        + "' has an unsupported descriptor value type");
                }

                if (!IsKnownTransactionPolicy(property.GetTransactionPolicy()))
                {
                    return RegistrationResult::Failure(
                        "property '" + type.GetName() + "." + property.GetName()
                        + "' has an unknown transaction policy");
                }

                if (property.GetTransactionPolicy()
                    == PropertyTransactionPolicy::AutomaticValue)
                {
                    if (!property.HasGetter() || !property.HasSetter()
                        || property.HasFlag(PropertyFlags::ReadOnly))
                    {
                        return RegistrationResult::Failure(
                            "automatic property '" + type.GetName() + "."
                            + property.GetName()
                            + "' requires a getter and setter and cannot be read-only");
                    }
                }

                const bool bIsSceneObjectReference =
                    property.GetValueType() == PropertyValueType::SceneObjectReference;
                const bool bHasReferenceMetadata =
                    property.GetSceneObjectReferenceMetadata().has_value();
                if (bIsSceneObjectReference != bHasReferenceMetadata)
                {
                    return RegistrationResult::Failure(
                        "property '" + type.GetName() + "." + property.GetName()
                        + (bIsSceneObjectReference
                            ? "' requires scene object reference metadata"
                            : "' has scene object reference metadata for a non-reference value"));
                }
                if (bIsSceneObjectReference)
                {
                    if (!property.HasPreparedSceneObjectReferenceAccess())
                    {
                        return RegistrationResult::Failure(
                            "scene object reference property '" + type.GetName()
                            + "." + property.GetName()
                            + "' requires explicit typed reference access");
                    }
                    const bool bPatchAllowed =
                        !property.GetSceneObjectReferenceMetadata()
                            ->IsRequired()
                        && !property.HasFlag(PropertyFlags::ReadOnly)
                        && property.HasSetter();
                    if (property.HasPreparedSceneObjectReferencePatch()
                        != bPatchAllowed)
                    {
                        return RegistrationResult::Failure(
                            "scene object reference property '" + type.GetName()
                            + "." + property.GetName()
                            + (bPatchAllowed
                                ? "' requires complete null/restore access"
                                : "' must not expose null/restore access"));
                    }
                }
            }
            return RegistrationResult::Success();
        }

        SchemaFingerprint ComputeTypeFingerprint(
            const TypeInfo& type,
            const TypeInfo* resolvedBaseType,
            const SchemaFingerprint& baseFingerprint)
        {
            SchemaFingerprintBuilder builder(1u);
            builder.AppendString(type.GetName());
            builder.AppendString(resolvedBaseType != nullptr
                    ? resolvedBaseType->GetName()
                    : type.GetBaseTypeName());
            builder.AppendU64(baseFingerprint.GetLane0());
            builder.AppendU64(baseFingerprint.GetLane1());

            if (type.GetProperties().size() > std::numeric_limits<std::uint32_t>::max())
            {
                throw std::length_error("reflection property count exceeds uint32 encoding");
            }
            builder.AppendU32(static_cast<std::uint32_t>(type.GetProperties().size()));
            for (const PropertyInfo& property : type.GetProperties())
            {
                builder.AppendString(type.GetName());
                builder.AppendString(property.GetName());
                builder.AppendU8(static_cast<std::uint8_t>(property.GetValueType()));
                builder.AppendU32(static_cast<std::uint32_t>(
                    property.GetFlags() & FingerprintedPropertyFlags));
                builder.AppendU8(static_cast<std::uint8_t>(property.GetTransactionPolicy()));

                const auto& referenceMetadata = property.GetSceneObjectReferenceMetadata();
                builder.AppendU8(referenceMetadata.has_value() ? 1u : 0u);
                if (referenceMetadata.has_value())
                {
                    builder.AppendU8(static_cast<std::uint8_t>(referenceMetadata->GetKind()));
                    builder.AppendU8(static_cast<std::uint8_t>(referenceMetadata->GetScope()));
                    builder.AppendU8(referenceMetadata->IsRequired() ? 1u : 0u);
                    builder.AppendString(referenceMetadata->GetExpectedReflectedTypeName());
                }
            }
            return builder.Finish();
        }

        SchemaFingerprint ComputeRegistryFingerprint(
            std::vector<const TypeInfo*> types,
            const std::map<const TypeInfo*, SchemaFingerprint>& typeFingerprints)
        {
            std::sort(
                types.begin(),
                types.end(),
                [](const TypeInfo* lhs, const TypeInfo* rhs)
                {
                    return lhs->GetName() < rhs->GetName();
                });

            if (types.size() > std::numeric_limits<std::uint32_t>::max())
            {
                throw std::length_error("reflection type count exceeds uint32 encoding");
            }
            SchemaFingerprintBuilder builder(2u);
            builder.AppendU32(static_cast<std::uint32_t>(types.size()));
            for (const TypeInfo* type : types)
            {
                const SchemaFingerprint fingerprint = typeFingerprints.at(type);
                builder.AppendString(type->GetName());
                builder.AppendU64(fingerprint.GetLane0());
                builder.AppendU64(fingerprint.GetLane1());
            }
            return builder.Finish();
        }
    }

    RegistrationResult TypeRegistry::RegisterType(TypeInfo type)
    {
        if (m_bFrozen)
        {
            return RegistrationResult::Failure(
                "type registry is frozen; cannot register type '" + type.GetName() + "'");
        }

        if (!type.GetId().IsValid())
        {
            return RegistrationResult::Failure("type '" + type.GetName() + "' has an invalid TypeId");
        }

        if (FindType(type.GetName()) != nullptr)
        {
            return RegistrationResult::Failure("type name already registered: " + type.GetName());
        }

        if (FindType(type.GetId()) != nullptr)
        {
            return RegistrationResult::Failure("type id already registered: " + type.GetName());
        }

        if (type.GetBaseType().has_value() && *type.GetBaseType() == type.GetId())
        {
            return RegistrationResult::Failure(
                "type '" + type.GetName() + "' cannot inherit from itself");
        }

        const RegistrationResult descriptorValidation =
            ValidateLocalPropertyDescriptors(type);
        if (!descriptorValidation.m_bSuccess)
        {
            return descriptorValidation;
        }

        Ant::UniquePtr<TypeInfo> ownedType = Ant::MakeUnique<TypeInfo>(std::move(type));
        const TypeInfo* const registeredType = ownedType.Get();
        m_Types.emplace_back(std::move(ownedType));

        bool bNameInserted = false;
        bool bRuntimeIdInserted = false;
        try
        {
            bNameInserted = m_ByName.emplace(registeredType->GetName(), registeredType).second;
            bRuntimeIdInserted = m_ByRuntimeId.emplace(
                registeredType->GetId().GetValue(),
                registeredType).second;
            m_TypeView.push_back(registeredType);
        }
        catch (...)
        {
            if (bRuntimeIdInserted)
            {
                m_ByRuntimeId.erase(registeredType->GetId().GetValue());
            }
            if (bNameInserted)
            {
                m_ByName.erase(registeredType->GetName());
            }
            m_Types.pop_back();
            throw;
        }

        return RegistrationResult::Success();
    }

    RegistrationResult TypeRegistry::Freeze()
    {
        if (m_bFrozen)
        {
            return RegistrationResult::Success();
        }

        for (const TypeInfo* type : m_TypeView)
        {
            if (!type->GetBaseType().has_value())
            {
                // Cross-type property validation below still applies to roots.
            }
            else if (FindType(*type->GetBaseType()) == nullptr)
            {
                const std::string baseName = type->GetBaseTypeName().empty()
                    ? std::to_string(type->GetBaseType()->GetValue())
                    : type->GetBaseTypeName();
                return RegistrationResult::Failure(
                    "type '" + type->GetName() + "' references unregistered base type '" +
                    baseName + "'");
            }

            for (const PropertyInfo& property : type->GetProperties())
            {
                const auto& referenceMetadata =
                    property.GetSceneObjectReferenceMetadata();
                if (!referenceMetadata.has_value())
                {
                    continue;
                }

                const std::string& expectedTypeName =
                    referenceMetadata->GetExpectedReflectedTypeName();
                if (!expectedTypeName.empty() && FindType(expectedTypeName) == nullptr)
                {
                    return RegistrationResult::Failure(
                        "property '" + type->GetName() + "." + property.GetName()
                        + "' references unregistered expected type '"
                        + expectedTypeName + "'");
                }
            }
        }

        enum class VisitColor : std::uint8_t
        {
            White,
            Gray,
            Black,
        };

        std::map<const TypeInfo*, VisitColor> colors;
        for (const TypeInfo* type : m_TypeView)
        {
            colors.emplace(type, VisitColor::White);
        }

        std::vector<const TypeInfo*> path;
        std::string cycleMessage;
        const std::function<bool(const TypeInfo*)> visit =
            [&](const TypeInfo* type)
            {
                VisitColor& color = colors[type];
                if (color == VisitColor::Black)
                {
                    return true;
                }
                if (color == VisitColor::Gray)
                {
                    const auto cycleStart = std::find(path.begin(), path.end(), type);
                    cycleMessage = "inheritance cycle detected: ";
                    for (auto current = cycleStart; current != path.end(); ++current)
                    {
                        if (current != cycleStart)
                        {
                            cycleMessage += " -> ";
                        }
                        cycleMessage += (*current)->GetName();
                    }
                    cycleMessage += " -> " + type->GetName();
                    return false;
                }

                color = VisitColor::Gray;
                path.push_back(type);
                if (type->GetBaseType().has_value())
                {
                    const TypeInfo* baseType = FindType(*type->GetBaseType());
                    if (baseType != nullptr && !visit(baseType))
                    {
                        return false;
                    }
                }
                path.pop_back();
                color = VisitColor::Black;
                return true;
            };

        for (const TypeInfo* type : m_TypeView)
        {
            if (!visit(type))
            {
                return RegistrationResult::Failure(std::move(cycleMessage));
            }
        }

        for (const TypeInfo* type : m_TypeView)
        {
            for (const PropertyInfo& property : type->GetProperties())
            {
                const TypeInfo* baseType = type->GetBaseType().has_value()
                    ? FindType(*type->GetBaseType())
                    : nullptr;
                while (baseType != nullptr)
                {
                    if (baseType->FindProperty(property.GetName()) != nullptr)
                    {
                        return RegistrationResult::Failure(
                            "type '" + type->GetName() + "' property '"
                            + property.GetName() + "' shadows inherited property from '"
                            + baseType->GetName() + "'");
                    }
                    baseType = baseType->GetBaseType().has_value()
                        ? FindType(*baseType->GetBaseType())
                        : nullptr;
                }
            }
        }

        std::map<const TypeInfo*, SchemaFingerprint> typeFingerprints;
        const std::function<SchemaFingerprint(const TypeInfo*)> computeFingerprint =
            [&](const TypeInfo* type)
            {
                const auto found = typeFingerprints.find(type);
                if (found != typeFingerprints.end())
                {
                    return found->second;
                }

                const TypeInfo* resolvedBaseType = nullptr;
                SchemaFingerprint baseFingerprint;
                if (type->GetBaseType().has_value())
                {
                    resolvedBaseType = FindType(*type->GetBaseType());
                    baseFingerprint = computeFingerprint(resolvedBaseType);
                }
                const SchemaFingerprint fingerprint =
                    ComputeTypeFingerprint(*type, resolvedBaseType, baseFingerprint);
                typeFingerprints.emplace(type, fingerprint);
                return fingerprint;
            };
        for (const TypeInfo* type : m_TypeView)
        {
            (void)computeFingerprint(type);
        }
        const SchemaFingerprint registryFingerprint =
            ComputeRegistryFingerprint(m_TypeView, typeFingerprints);

        for (Ant::UniquePtr<TypeInfo>& type : m_Types)
        {
            type->m_SchemaFingerprint = typeFingerprints.at(type.Get());
        }
        m_SchemaFingerprint = registryFingerprint;
        m_bFrozen = true;
        return RegistrationResult::Success();
    }

    bool TypeRegistry::IsFrozen() const noexcept
    {
        return m_bFrozen;
    }

    SchemaFingerprint TypeRegistry::GetSchemaFingerprint() const noexcept
    {
        return m_SchemaFingerprint;
    }

    std::optional<FrozenPropertyIdentity> TypeRegistry::ResolveFrozenPropertyIdentity(
        std::string_view declaringTypeName,
        std::string_view canonicalPropertyPath) const
    {
        if (!m_bFrozen)
        {
            return std::nullopt;
        }

        const TypeInfo* declaringType = nullptr;
        for (const TypeInfo* type : m_TypeView)
        {
            if (std::string_view(type->GetName()) == declaringTypeName)
            {
                declaringType = type;
                break;
            }
        }
        if (declaringType == nullptr || !declaringType->GetSchemaFingerprint().IsValid())
        {
            return std::nullopt;
        }

        const PropertyInfo* declaredProperty = nullptr;
        for (const PropertyInfo& property : declaringType->GetProperties())
        {
            if (std::string_view(property.GetName()) == canonicalPropertyPath)
            {
                declaredProperty = &property;
                break;
            }
        }
        if (declaredProperty == nullptr)
        {
            return std::nullopt;
        }

        return FrozenPropertyIdentity(
            declaringType->GetName(),
            declaredProperty->GetName(),
            declaredProperty->GetValueType(),
            declaredProperty->GetTransactionPolicy(),
            declaringType->GetSchemaFingerprint());
    }

    const TypeInfo* TypeRegistry::FindType(const std::string& name) const noexcept
    {
        return FindType(std::string_view(name));
    }

    const TypeInfo* TypeRegistry::FindType(std::string_view name) const noexcept
    {
        for (const TypeInfo* type : m_TypeView)
        {
            if (type != nullptr && std::string_view(type->GetName()) == name)
            {
                return type;
            }
        }
        return nullptr;
    }

    const TypeInfo* TypeRegistry::FindType(TypeId id) const noexcept
    {
        const auto found = m_ByRuntimeId.find(id.GetValue());
        return found != m_ByRuntimeId.end() ? found->second : nullptr;
    }

    const std::vector<const TypeInfo*>& TypeRegistry::GetTypes() const noexcept
    {
        return m_TypeView;
    }

    void TypeRegistry::Clear()
    {
        if (m_bFrozen)
        {
            return;
        }

        m_ByRuntimeId.clear();
        m_ByName.clear();
        m_TypeView.clear();
        m_Types.clear();
        m_SchemaFingerprint = SchemaFingerprint{};
    }
}
