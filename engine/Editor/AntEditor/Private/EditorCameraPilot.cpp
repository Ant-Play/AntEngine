#include "EditorCameraPilot.h"

#include "Actor.h"
#include "CameraComponent.h"
#include "EditorContext.h"
#include "PropertyValue.h"

#include <cmath>

namespace Ant::Editor
{
    namespace
    {
        using Result=Ant::Result<EditorCameraPilot,std::string>;
        using Ant::Math::Transform;
        const Ant::Scene::CameraComponent* FindCamera(const EditorContext& context)
        {
            if(!context.CanEditSelection() || context.IsInspectingAsset() || context.Timeline().IsOpen() ||
                !context.GetSelection().GetAdditionalActors().empty()) return nullptr;
            const auto id=context.GetDocument().GetSelectedActorId();
            const auto* owner=context.GetWorld().GetSceneObjectRegistry().ResolveActor(id).m_Actor;
            return owner && owner->GetRootComponent()?owner->GetComponent<Ant::Scene::CameraComponent>():nullptr;
        }
    }

    Ant::Result<EditorCameraPilot,std::string> EditorCameraPilot::FromSelection(const EditorContext& context)
    {
        const auto* camera=FindCamera(context);
        if(!camera) return Result::Failure("Select one unlocked camera in the level to pilot it");
        const auto view=camera->GetWorldTransform();
        if(!view.IsValid() || view.ToMatrix().ContainsNaN() ||
            !view.GetScale().IsNearlyEqual({1,1,1},1.e-6))
            return Result::Failure("Piloting requires unit world scale on the camera");
        EditorCameraPilot pilot;
        const auto* actor=camera->GetOwner();
        pilot.m_Scene=context.GetDocument().GetSceneId();
        pilot.m_Actor=actor->GetSceneObjectId();
        pilot.m_Component=camera->GetSceneObjectId();
        pilot.m_Name=actor->GetDebugLabel();
        pilot.m_WorldRevision=context.GetWorld().GetMutationRevision();
        pilot.m_Root=actor->GetActorTransform();
        pilot.m_Source=view;
        pilot.m_Fov=camera->GetFieldOfViewYDegrees();
        pilot.m_Aspect=camera->GetAspectRatio();
        pilot.m_Near=camera->GetNearClipPlane();
        pilot.m_Far=camera->GetFarClipPlane();
        pilot.Reset();
        return Result::Success(std::move(pilot));
    }

    bool EditorCameraPilot::Current(const EditorContext& context) const
    {
        if(m_Scene!=context.GetDocument().GetSceneId() || m_Actor!=context.GetDocument().GetSelectedActorId() ||
           m_WorldRevision!=context.GetWorld().GetMutationRevision()) return false;
        const auto* camera=FindCamera(context);
        return camera && m_Component==camera->GetSceneObjectId() && camera->GetWorldTransform().IsNearlyEqual(m_Source,1.e-7) &&
            camera->GetFieldOfViewYDegrees()==m_Fov && camera->GetAspectRatio()==m_Aspect;
    }

    void EditorCameraPilot::Reset() noexcept
    {
        pose=m_Source;
        fov=m_Fov;
        format=0;
    }

    bool EditorCameraPilot::Changed() const noexcept
    {
        return !pose.IsNearlyEqual(m_Source,1.e-8) || std::abs(fov-m_Fov)>1.e-8 || std::abs(Aspect()-m_Aspect)>1.e-8;
    }

    double EditorCameraPilot::Aspect() const noexcept
    {
        return format && format<Formats.size()?Formats[format].ratio:m_Aspect;
    }

    double EditorCameraPilot::Travel() const noexcept
    {
        return (pose.GetLocation()-m_Source.GetLocation()).Length();
    }

    Ant::Status EditorCameraPilot::Apply(EditorContext& context) const
    {
        if(!Current(context)) return Ant::Status::Failure("Camera or level changed while piloting");
        if(!pose.IsValid() || pose.ToMatrix().ContainsNaN() || !pose.GetScale().IsNearlyEqual({1,1,1},1.e-6) ||
            !(fov>0. && fov<180.) || format>=Formats.size())
            return Ant::Status::Failure("Invalid camera pose, field of view or aspect ratio");
        if(!Changed()) return Ant::Status::Success();
        auto& doc=context.GetDocument();
        // Apply the rigid world delta to the actor, keeping an offset camera
        // component and siblings in the same relative frame.
        const auto move=[&](){return doc.SetTransform(m_Actor,(pose*m_Source.Inversed())*m_Root);};
        const bool moved=!pose.IsNearlyEqual(m_Source,1.e-8);
        const bool lens=std::abs(fov-m_Fov)>1.e-8;
        const bool gate=std::abs(Aspect()-m_Aspect)>1.e-8;
        if(!lens && !gate) return move();
        using Value=Ant::Reflection::PropertyValue;
        auto status=doc.BeginTransaction();
        if(!status) return status;
        if(moved) status=move();
        if(status && lens) status=doc.SetProperty(m_Component,"FieldOfViewYDegrees",Value::FromDouble(fov));
        if(status && gate) status=doc.SetProperty(m_Component,"AspectRatio",Value::FromDouble(Aspect()));
        if(status) status=doc.CommitTransaction();
        if(!status && doc.IsTransactionActive())
            if(auto undo=doc.CancelTransaction();!undo)
                return Ant::Status::Failure(status.GetError()+" / rollback: "+undo.GetError());
        return status;
    }
}
