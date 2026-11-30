#pragma once

#include "PropertyFlags.h"
#include "PropertyValue.h"
#include "PreparedPropertyWrite.h"
#include "PreparedSceneObjectReferenceAccess.h"
#include "Misc/Result.h"

#include <functional>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

namespace Ant::Reflection
{
    struct PropertyValidationResult
    {
        PropertyValidationResult()
            : m_Message(std::size_t{0}, '\0')
        {
        }
        PropertyValidationResult(const PropertyValidationResult&) = default;
        PropertyValidationResult& operator=(const PropertyValidationResult&) = default;
        PropertyValidationResult(PropertyValidationResult&& other)
            : m_bSuccess(other.m_bSuccess)
            , m_Message(other.m_Message)
        {
        }
        PropertyValidationResult& operator=(PropertyValidationResult&& other)
        {
            if (this != &other)
            {
                m_bSuccess = other.m_bSuccess;
                m_Message = other.m_Message;
            }
            return *this;
        }

        bool m_bSuccess = false;
        std::string m_Message;

        static PropertyValidationResult Success()
        {
            return PropertyValidationResult(true);
        }

        static PropertyValidationResult Failure(const std::string& message)
        {
            return PropertyValidationResult(message);
        }

    private:
        explicit PropertyValidationResult(bool bSuccess)
            : m_bSuccess(bSuccess)
            , m_Message(std::size_t{0}, '\0')
        {
        }

        explicit PropertyValidationResult(const std::string& message)
            : m_Message(message)
        {
        }

    public:
    };

    enum class SceneObjectReferenceKind : std::uint8_t
    {
        Actor,
        Component,
    };

    enum class SceneObjectReferenceScope : std::uint8_t
    {
        SameScene,
    };

    class SceneObjectReferenceMetadata final
    {
    public:
        static SceneObjectReferenceMetadata Actor(
            bool bRequired,
            std::string expectedReflectedTypeName = {});
        static SceneObjectReferenceMetadata Component(
            bool bRequired,
            std::string expectedReflectedTypeName = {});

        [[nodiscard]] SceneObjectReferenceKind GetKind() const noexcept;
        [[nodiscard]] SceneObjectReferenceScope GetScope() const noexcept;
        [[nodiscard]] bool IsRequired() const noexcept;
        [[nodiscard]] const std::string& GetExpectedReflectedTypeName() const noexcept;

    private:
        SceneObjectReferenceMetadata(
            SceneObjectReferenceKind kind,
            bool bRequired,
            std::string expectedReflectedTypeName);

        SceneObjectReferenceKind m_Kind = SceneObjectReferenceKind::Actor;
        SceneObjectReferenceScope m_Scope = SceneObjectReferenceScope::SameScene;
        bool m_bRequired = false;
        std::string m_ExpectedReflectedTypeName;
    };

    struct PropertyEditorMetadata
    {
        std::string m_DisplayName;
        std::string m_Category;
        std::optional<double> m_MinValue;
        std::optional<double> m_MaxValue;
    };

    struct PropertyAccessResult
    {
        PropertyAccessResult()
            : m_Message(std::size_t{0}, '\0')
        {
        }
        PropertyAccessResult(const PropertyAccessResult&) = default;
        PropertyAccessResult& operator=(const PropertyAccessResult&) = default;
        PropertyAccessResult(PropertyAccessResult&& other)
            : m_bSuccess(other.m_bSuccess)
            , m_Value(other.m_Value)
            , m_Message(other.m_Message)
        {
        }
        PropertyAccessResult& operator=(PropertyAccessResult&& other)
        {
            if (this != &other)
            {
                m_bSuccess = other.m_bSuccess;
                m_Value = other.m_Value;
                m_Message = other.m_Message;
            }
            return *this;
        }

        bool m_bSuccess = false;
        PropertyValue m_Value;
        std::string m_Message;

        static PropertyAccessResult Success()
        {
            PropertyAccessResult result;
            result.m_bSuccess = true;
            return result;
        }

        static PropertyAccessResult Success(const PropertyValue& value)
        {
            return PropertyAccessResult(value);
        }

        static PropertyAccessResult Failure(const std::string& message)
        {
            return PropertyAccessResult(message);
        }

    private:
        explicit PropertyAccessResult(const PropertyValue& value)
            : m_bSuccess(true)
            , m_Value(value)
            , m_Message(std::size_t{0}, '\0')
        {
        }

        explicit PropertyAccessResult(const std::string& message)
            : m_Message(message)
        {
        }

    public:
    };

    class PropertyInfo final
    {
    public:
        using Getter = std::function<PropertyAccessResult(const void*)>;
        using Setter = std::function<PropertyAccessResult(void*, const PropertyValue&)>;
        using ValueDomainValidator =
            std::function<PropertyValidationResult(const PropertyValue&)>;
        using ObjectValueValidator =
            std::function<PropertyValidationResult(const void*, const PropertyValue&)>;
        using PreparedWriteFactory = std::function<Ant::Result<
            PreparedPropertyWrite,
            PropertyValidationResult>(
                void*,
                const FrozenPropertyIdentity&,
                const PropertyValue&,
                const PropertyValue&)>;
        using PreparedReferenceAccessFactory = std::function<Ant::Result<
            PreparedSceneObjectReferenceAccess,
            PropertyValidationResult>(
                void*,
                const FrozenPropertyIdentity&,
                Ant::Scene::SceneObjectId)>;

        PropertyInfo(
            std::string name,
            PropertyValueType valueType,
            PropertyFlags flags,
            PropertyTransactionPolicy transactionPolicy,
            Getter getter,
            Setter setter,
            PropertyEditorMetadata metadata,
            ValueDomainValidator valueDomainValidator = {},
            ObjectValueValidator objectValueValidator = {},
            std::optional<SceneObjectReferenceMetadata> sceneObjectReferenceMetadata = std::nullopt,
            PreparedWriteFactory preparedWriteFactory = {},
            PreparedReferenceAccessFactory preparedReferenceAccessFactory = {});

        template <typename TObject, typename TValue, typename TGetter, typename TSetter>
        static PropertyInfo Create(
            std::string name,
            PropertyValueType valueType,
            PropertyFlags flags,
            PropertyTransactionPolicy transactionPolicy,
            TGetter&& getter,
            TSetter&& setter,
            PropertyEditorMetadata metadata,
            ValueDomainValidator valueDomainValidator = {},
            ObjectValueValidator objectValueValidator = {},
            std::optional<SceneObjectReferenceMetadata> sceneObjectReferenceMetadata = std::nullopt)
        {
            return PropertyInfo(
                std::move(name),
                valueType,
                flags,
                transactionPolicy,
                [getter = std::forward<TGetter>(getter)](const void* object)
                {
                    if constexpr (!PropertyValueTraits<TValue>::Supported)
                    {
                        return PropertyAccessResult::Failure("unsupported reflected property value type");
                    }
                    else
                    {
                        const auto& typedObject = *static_cast<const TObject*>(object);
                        const auto& typedValue = getter(typedObject);
                        const PropertyValue reflectedValue =
                            PropertyValueTraits<TValue>::ToValue(typedValue);
                        PropertyAccessResult access =
                            PropertyAccessResult::Success(reflectedValue);
                        return access;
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
                        std::optional<TValue> typedValue;
                        try
                        {
                            typedValue.emplace(PropertyValueTraits<TValue>::FromValue(value));
                        }
                        catch (const std::bad_variant_access&)
                        {
                            return PropertyAccessResult::Failure("property value type mismatch");
                        }
                        setter(typedObject, std::move(*typedValue));
                        return PropertyAccessResult::Success();
                    }
                },
                std::move(metadata),
                std::move(valueDomainValidator),
                std::move(objectValueValidator),
                std::move(sceneObjectReferenceMetadata));
        }

        template <typename TObject, typename TValue, typename TConverter>
        static PropertyInfo WithPreparedWrite(
            PropertyInfo property,
            PreparedPropertyWriteAccess<TObject, TValue> preparedAccess,
            TConverter&& converter)
        {
            using Converter = std::decay_t<TConverter>;
            struct PreparedValue final
            {
                PreparedValue(
                    const PropertyValue& value,
                    typename PreparedPropertyWriteAccess<TObject, TValue>::ApplyFn
                        apply,
                    const Converter& converter)
                    : m_Value(converter(value))
                    , m_Apply(apply)
                {
                }

                TValue m_Value;
                typename PreparedPropertyWriteAccess<TObject, TValue>::ApplyFn
                    m_Apply = nullptr;
            };

            PreparedWriteFactory factory;
            if (preparedAccess.IsValid())
            {
                factory = [preparedAccess,
                           converter = Converter(
                               std::forward<TConverter>(converter))](
                              void* object,
                              const FrozenPropertyIdentity& identity,
                              const PropertyValue& currentValue,
                              const PropertyValue& value)
                    -> Ant::Result<PreparedPropertyWrite, PropertyValidationResult>
                {
                    std::uint64_t authorizationIdentity = 0;
                    std::uint64_t candidateAssociation = 0;
                    (void)preparedAccess.m_CaptureAuthorization(
                        object,
                        identity,
                        currentValue,
                        authorizationIdentity,
                        candidateAssociation);

                    Ant::UniquePtr<PreparedValue> preparedValue =
                        Ant::MakeUnique<PreparedValue>(
                            value,
                            preparedAccess.m_Apply,
                            converter);
                    PreparedPropertyWrite prepared =
                        PreparedPropertyWrite::Create(
                            object,
                            identity,
                            authorizationIdentity,
                            candidateAssociation,
                            preparedValue.Get(),
                            [](void* exactTarget,
                               void* ownedValue,
                               const FrozenPropertyIdentity& property,
                               std::uint64_t exactAuthorizationIdentity,
                               std::uint64_t exactCandidateAssociation) noexcept
                            {
                                auto& preparedValueState =
                                    *static_cast<PreparedValue*>(ownedValue);
                                    return preparedValueState.m_Apply(
                                    exactTarget,
                                    std::move(preparedValueState.m_Value),
                                    property,
                                    exactAuthorizationIdentity,
                                    exactCandidateAssociation);
                            },
                            [](void* ownedValue) noexcept
                            {
                                Ant::DefaultDelete<PreparedValue>{}(
                                    static_cast<PreparedValue*>(ownedValue));
                            });
                    (void)preparedValue.Release();
                    return Ant::Result<
                        PreparedPropertyWrite,
                        PropertyValidationResult>::Success(
                            std::move(prepared));
                };
            }

            property.m_PreparedWriteFactory = std::move(factory);
            return property;
        }

        template <typename TObject>
        static PropertyInfo WithSceneObjectReferenceAccess(
            PropertyInfo property,
            PreparedSceneObjectReferenceAccessRegistration<TObject>
                registration)
        {
            if (registration.HasValidator()
                && registration.HasCompletePatch())
            {
                property.m_bPreparedReferenceHasPatch =
                    registration.m_ApplyNull != nullptr;
                property.m_PreparedReferenceAccessFactory =
                    [registration](
                        void* owner,
                        const FrozenPropertyIdentity& identity,
                        Ant::Scene::SceneObjectId expectedTarget)
                    -> Ant::Result<
                        PreparedSceneObjectReferenceAccess,
                        PropertyValidationResult>
                {
                    std::uint64_t authorizationIdentity = 0;
                    std::uint64_t contextStamp = 0;
                    if (!registration.m_CaptureAuthorization(
                            owner,
                            identity,
                            expectedTarget,
                            authorizationIdentity,
                            contextStamp))
                    {
                        return Ant::Result<
                            PreparedSceneObjectReferenceAccess,
                            PropertyValidationResult>::Failure(
                                PropertyValidationResult::Failure(
                                    "prepared scene object reference authorization capture failed"));
                    }
                    return Ant::Result<
                        PreparedSceneObjectReferenceAccess,
                        PropertyValidationResult>::Success(
                            PreparedSceneObjectReferenceAccess::Create(
                                owner,
                                identity,
                                expectedTarget,
                                authorizationIdentity,
                                contextStamp,
                                registration.m_ValidateExpected,
                                registration.m_ApplyNull,
                                registration.m_RestoreExpected));
                };
            }
            return property;
        }

        template <typename TObject, typename TValue, typename TGetter, typename TSetter>
        static PropertyInfo CreateWithPreparedWrite(
            std::string name,
            PropertyValueType valueType,
            PropertyFlags flags,
            PropertyTransactionPolicy transactionPolicy,
            TGetter&& getter,
            TSetter&& setter,
            PreparedPropertyWriteAccess<TObject, TValue> preparedAccess,
            PropertyEditorMetadata metadata,
            ValueDomainValidator valueDomainValidator = {},
            ObjectValueValidator objectValueValidator = {},
            std::optional<SceneObjectReferenceMetadata> sceneObjectReferenceMetadata = std::nullopt)
        {

            PropertyInfo result = Create<TObject, TValue>(
                std::move(name),
                valueType,
                flags,
                transactionPolicy,
                std::forward<TGetter>(getter),
                std::forward<TSetter>(setter),
                std::move(metadata),
                std::move(valueDomainValidator),
                std::move(objectValueValidator),
                std::move(sceneObjectReferenceMetadata));
            return WithPreparedWrite<TObject, TValue>(
                std::move(result),
                preparedAccess,
                [](const PropertyValue& value)
                {
                    return PropertyValueTraits<TValue>::FromValue(value);
                });
        }

        template <typename TObject, typename TValue, typename TGetter>
        static PropertyInfo CreateReadOnly(
            std::string name,
            PropertyValueType valueType,
            PropertyFlags flags,
            PropertyTransactionPolicy transactionPolicy,
            TGetter&& getter,
            PropertyEditorMetadata metadata,
            ValueDomainValidator valueDomainValidator = {},
            ObjectValueValidator objectValueValidator = {},
            std::optional<SceneObjectReferenceMetadata> sceneObjectReferenceMetadata = std::nullopt)
        {
            return PropertyInfo(
                std::move(name),
                valueType,
                flags | PropertyFlags::ReadOnly,
                transactionPolicy,
                [getter = std::forward<TGetter>(getter)](const void* object)
                {
                    if constexpr (!PropertyValueTraits<TValue>::Supported)
                    {
                        return PropertyAccessResult::Failure("unsupported reflected property value type");
                    }
                    else
                    {
                        const auto& typedObject = *static_cast<const TObject*>(object);
                        const auto& typedValue = getter(typedObject);
                        const PropertyValue reflectedValue =
                            PropertyValueTraits<TValue>::ToValue(typedValue);
                        return PropertyAccessResult::Success(reflectedValue);
                    }
                },
                {},
                std::move(metadata),
                std::move(valueDomainValidator),
                std::move(objectValueValidator),
                std::move(sceneObjectReferenceMetadata));
        }

        [[nodiscard]] const std::string& GetName() const noexcept;
        [[nodiscard]] PropertyValueType GetValueType() const noexcept;
        [[nodiscard]] PropertyFlags GetFlags() const noexcept;
        [[nodiscard]] PropertyTransactionPolicy GetTransactionPolicy() const noexcept;
        [[nodiscard]] const PropertyEditorMetadata& GetMetadata() const noexcept;
        [[nodiscard]] const std::optional<SceneObjectReferenceMetadata>&
        GetSceneObjectReferenceMetadata() const noexcept;
        [[nodiscard]] bool HasFlag(PropertyFlags flag) const noexcept;
        [[nodiscard]] bool HasGetter() const noexcept;
        [[nodiscard]] bool HasSetter() const noexcept;
        [[nodiscard]] bool HasPreparedStagedWrite() const noexcept;
        [[nodiscard]] bool
        HasPreparedSceneObjectReferenceAccess() const noexcept;
        [[nodiscard]] bool
        HasPreparedSceneObjectReferencePatch() const noexcept;
        [[nodiscard]] PropertyValidationResult ValidateValueDomain(
            const PropertyValue& value) const;
        [[nodiscard]] PropertyValidationResult ValidateValue(
            const void* object,
            const PropertyValue& value) const;
        [[nodiscard]] PropertyAccessResult GetValue(const void* object) const;
        [[nodiscard]] PropertyAccessResult SetValue(void* object, const PropertyValue& value) const;
        [[nodiscard]] Ant::Result<PreparedPropertyWrite, PropertyValidationResult>
        PrepareStagedWrite(
            void* exactTarget,
            const FrozenPropertyIdentity& propertyIdentity,
            PropertyValue value) const;
        [[nodiscard]] Ant::Result<
            PreparedSceneObjectReferenceAccess,
            PropertyValidationResult>
        PrepareSceneObjectReferenceAccess(
            void* exactOwner,
            const FrozenPropertyIdentity& propertyIdentity,
            Ant::Scene::SceneObjectId expectedTarget) const;

    private:
        std::string m_Name;
        PropertyValueType m_ValueType = PropertyValueType::Unsupported;
        PropertyFlags m_Flags = PropertyFlags::None;
        PropertyTransactionPolicy m_TransactionPolicy =
            PropertyTransactionPolicy::NotTransactional;
        Getter m_Getter;
        Setter m_Setter;
        PropertyEditorMetadata m_Metadata;
        ValueDomainValidator m_ValueDomainValidator;
        ObjectValueValidator m_ObjectValueValidator;
        std::optional<SceneObjectReferenceMetadata> m_SceneObjectReferenceMetadata;
        PreparedWriteFactory m_PreparedWriteFactory;
        PreparedReferenceAccessFactory m_PreparedReferenceAccessFactory;
        bool m_bPreparedReferenceHasPatch = false;
    };
}
