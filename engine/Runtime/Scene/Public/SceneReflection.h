#pragma once

#include "ActorComponent.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "Templates/UniquePtr.h"
#include "WorldMutationBatch.h"

#include <string>
#include <string_view>
#include <typeindex>

namespace Ant::Scene
{
    class SceneComponent;

    class ReflectedWorldMutationReferenceContextOwner final
    {
    public:
        ReflectedWorldMutationReferenceContextOwner();
        ReflectedWorldMutationReferenceContextOwner(
            ReflectedWorldMutationReferenceContextOwner&&) noexcept;
        ReflectedWorldMutationReferenceContextOwner& operator=(
            ReflectedWorldMutationReferenceContextOwner&&) noexcept;
        ReflectedWorldMutationReferenceContextOwner(
            const ReflectedWorldMutationReferenceContextOwner&) = delete;
        ReflectedWorldMutationReferenceContextOwner& operator=(
            const ReflectedWorldMutationReferenceContextOwner&) = delete;
        ~ReflectedWorldMutationReferenceContextOwner() noexcept;

    private:
        class State;
        Ant::UniquePtr<State> m_State;

        friend class ReflectedWorldMutationReferenceSource;
        friend class WorldMutationBatchTestAccess;
    };

    class ReflectedWorldMutationReferenceSource final
        : public IWorldMutationReferenceSource
    {
    public:
        explicit ReflectedWorldMutationReferenceSource(
            ReflectedWorldMutationReferenceContextOwner& contexts) noexcept;

        [[nodiscard]] Ant::Result<
            std::vector<WorldMutationReferenceFact>,
            WorldMutationError>
        Capture(const WorldMutationProjectedReferenceView& view) const override;

    private:
        ReflectedWorldMutationReferenceContextOwner::State* m_Contexts =
            nullptr;
    };

    using SceneComponentFactory = Ant::UniquePtr<ActorComponent> (*)();

    struct SceneComponentReflectionDescriptor
    {
        Ant::Reflection::TypeInfo m_TypeInfo;
        std::type_index m_RuntimeType;
        SceneComponentFactory m_Factory = nullptr;
    };

    class SceneComponentTypeDescriptor final
    {
    public:
        [[nodiscard]] std::string_view GetReflectedTypeName() const noexcept;
        [[nodiscard]] Ant::Reflection::TypeId GetTypeId() const noexcept;
        [[nodiscard]] std::type_index GetRuntimeType() const noexcept;

    private:
        SceneComponentTypeDescriptor(
            std::string reflectedTypeName,
            Ant::Reflection::TypeId typeId,
            std::type_index runtimeType);

        std::string m_ReflectedTypeName;
        Ant::Reflection::TypeId m_TypeId;
        std::type_index m_RuntimeType{ typeid(void) };

        friend Ant::Reflection::RegistrationResult
        RegisterSceneComponentReflection(
            Ant::Reflection::TypeRegistry& registry,
            SceneComponentReflectionDescriptor descriptor);
    };

    [[nodiscard]] Ant::Reflection::RegistrationResult RegisterSceneComponentReflection(
        Ant::Reflection::TypeRegistry& registry,
        SceneComponentReflectionDescriptor descriptor);

    [[nodiscard]] Ant::Reflection::RegistrationResult RegisterSceneReflection(
        Ant::Reflection::TypeRegistry& registry);

    [[nodiscard]] Ant::UniquePtr<ActorComponent> CreateComponentByTypeName(
        const Ant::Reflection::TypeRegistry& registry,
        const std::string& typeName);

    [[nodiscard]] const SceneComponentTypeDescriptor*
    FindSceneComponentTypeDescriptor(
        const Ant::Reflection::TypeRegistry& registry,
        std::string_view reflectedTypeName) noexcept;

    [[nodiscard]] const SceneComponentTypeDescriptor*
    FindSceneComponentTypeDescriptor(
        const Ant::Reflection::TypeRegistry& registry,
        const ActorComponent& component) noexcept;

    [[nodiscard]] Ant::UniquePtr<ActorComponent>
    CreateDetachedComponentForSceneLoad(
        const Ant::Reflection::TypeRegistry& registry,
        std::string_view reflectedTypeName);

    [[nodiscard]] std::string GetComponentReflectionTypeName(const ActorComponent& component);

    [[nodiscard]] SceneComponent* TryGetSceneComponent(ActorComponent& component) noexcept;
    [[nodiscard]] const SceneComponent* TryGetSceneComponent(const ActorComponent& component) noexcept;
}
