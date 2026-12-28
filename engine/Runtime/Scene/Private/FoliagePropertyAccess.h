#pragma once

#include "FoliageComponent.h"
#include "PreparedAuthoredPropertyAccess.h"
#include "TypeInfo.h"

namespace Ant::Scene
{
    class FoliagePropertyAccess
    {
        using Settings=FoliageComponent::Settings;
        template <auto Member>
        static void Add(Ant::Reflection::TypeInfo& type, const char* name)
        {
            using namespace Ant::Reflection;
            using Value=std::remove_cvref_t<decltype(Settings{}.*Member)>;
            using Traits=PropertyValueTraits<Value>;
            const auto valueType=Traits::ToValue(Settings{}.*Member).GetType();
            type.AddProperty(PropertyInfo::CreateWithPreparedWrite<FoliageComponent,Value>(
                name,valueType,PropertyFlags::Editable|PropertyFlags::Serializable|PropertyFlags::DefaultIfMissing,
                PropertyTransactionPolicy::AutomaticValue,
                [](const FoliageComponent& component){return component.GetFoliage().*Member;},
                [](FoliageComponent& component,Value value){
                    auto next=component.GetFoliage();
                    next.*Member=value;
                    (void)component.SetFoliage(next);
                },
                PreparedPropertyWriteAccess<FoliageComponent,Value>{
                    .m_CaptureAuthorization=&PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
                    .m_Apply=[](void* target, Value&& value, const FrozenPropertyIdentity& property,
                                std::uint64_t authorization,std::uint64_t association) noexcept {
                        auto* member=PreparedAuthoredPropertyAccess::ClaimComponentAuthorization(
                            target,property,authorization,association);
                        if (!member) return false;
                        auto& component=*static_cast<FoliageComponent*>(member);
                        auto next=component.GetFoliage();
                        next.*Member=value;
                        return component.Apply(next,true);
                    }},
                PropertyEditorMetadata{.m_DisplayName=name,.m_Category="Foliage"},
                [](const PropertyValue& value) {
                    Settings next;
                    next.*Member=Traits::FromValue(value);
                    return next.Valid()?PropertyValidationResult::Success():
                        PropertyValidationResult::Failure("invalid foliage settings");
                }));
        }
      public:
        static void AddProperties(Ant::Reflection::TypeInfo& type)
        {
            Add<&Settings::m_Species>(type,"Species");
            Add<&Settings::m_Seed>(type,"PlantSeed");
            Add<&Settings::m_Layer>(type,"DetailLayer");
            Add<&Settings::m_CullDistance>(type,"CullDistance");
        }
    };
}
