#include "Components/DynamicInstanceComponent.h"
#include "Systems/DynamicInstanceSubsystem.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

UDynamicInstanceComponent::UDynamicInstanceComponent()
{
    // Centralized evaluation runs in UDynamicInstanceSubsystem (zero per-object Tick).
    PrimaryComponentTick.bCanEverTick = false;
}

void UDynamicInstanceComponent::BeginPlay()
{
    Super::BeginPlay();

    ResolveTargetMesh();

    if (UWorld* World = GetWorld())
    {
        if (UDynamicInstanceSubsystem* Subsystem = World->GetSubsystem<UDynamicInstanceSubsystem>())
        {
            Subsystem->RegisterComponent(this);
        }
    }
}

void UDynamicInstanceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UWorld* World = GetWorld())
    {
        if (UDynamicInstanceSubsystem* Subsystem = World->GetSubsystem<UDynamicInstanceSubsystem>())
        {
            Subsystem->UnregisterComponent(this);
        }
    }

    Super::EndPlay(EndPlayReason);
}

void UDynamicInstanceComponent::SetOptimizationLevel(EDynamicRepresentationState NewLevel)
{
    bUseManualLevelOverride = true;
    ManualOptimizationLevel = NewLevel;
}

void UDynamicInstanceComponent::ClearOptimizationLevelOverride()
{
    bUseManualLevelOverride = false;
}

void UDynamicInstanceComponent::SetOptimizationDistance(float NewActualActorDistance)
{
    ActualActorDistance = FMath::Max(50.0f, NewActualActorDistance);
}

UMeshComponent* UDynamicInstanceComponent::ResolveTargetMesh()
{
    if (TargetMesh)
    {
        return TargetMesh;
    }

    if (AActor* Owner = GetOwner())
    {
        if (UStaticMeshComponent* StaticMesh = Owner->FindComponentByClass<UStaticMeshComponent>())
        {
            TargetMesh = StaticMesh;
        }
        else
        {
            TargetMesh = Owner->FindComponentByClass<USkeletalMeshComponent>();
        }
    }
    return TargetMesh;
}

UStaticMeshComponent* UDynamicInstanceComponent::GetTargetStaticMesh() const
{
    return Cast<UStaticMeshComponent>(TargetMesh);
}

USkeletalMeshComponent* UDynamicInstanceComponent::GetTargetSkeletalMesh() const
{
    return Cast<USkeletalMeshComponent>(TargetMesh);
}

EDynamicRepresentationState UDynamicInstanceComponent::EvaluateDesiredState(float DistanceToViewer, float ApproxScreenSize, bool bIsCameraVisible) const
{
    if (!bEnableOptimization || bExcludeFromInstancing)
    {
        return EDynamicRepresentationState::FullActor;
    }

    if (bUseManualLevelOverride)
    {
        return ManualOptimizationLevel;
    }

    if (bKeepRealWhileMoving && TargetMesh && TargetMesh->IsSimulatingPhysics())
    {
        if (TargetMesh->GetComponentVelocity().SizeSquared() > FMath::Square(MinMovingSpeed))
        {
            return EDynamicRepresentationState::FullActor;
        }
    }

    if (OptimizationMode == EDynamicOptimizationMode::CustomParameter)
    {
        if (OnEvaluateCustomState.IsBound())
        {
            return OnEvaluateCustomState.Execute(GetOwner(), DistanceToViewer, ApproxScreenSize);
        }
        return CustomParameterValue > 0.0f ? EDynamicRepresentationState::FullActor : EDynamicRepresentationState::Instanced;
    }

    if (OptimizationMode == EDynamicOptimizationMode::CameraVisibility && !bIsCameraVisible)
    {
        return EDynamicRepresentationState::Culled;
    }

    if (OptimizationMode == EDynamicOptimizationMode::ScreenSize)
    {
        if (ApproxScreenSize >= MinScreenSizeForFullActor)
        {
            return EDynamicRepresentationState::FullActor;
        }
        if (ApproxScreenSize >= MinScreenSizeForInstanced && bEnableDynamicInstancing)
        {
            return EDynamicRepresentationState::Instanced;
        }
        return EDynamicRepresentationState::Culled;
    }

    if (!bEnableDistanceOptimization && OptimizationMode == EDynamicOptimizationMode::Distance)
    {
        return EDynamicRepresentationState::FullActor;
    }

    const float Hyst = TransitionHysteresis;
    const float FullThreshold = (CurrentState == EDynamicRepresentationState::FullActor) ? (ActualActorDistance + Hyst) : ActualActorDistance;
    const float CullingThreshold = (CurrentState == EDynamicRepresentationState::Culled) ? FMath::Max(0.0f, CullingDistance - Hyst) : CullingDistance;

    EDynamicRepresentationState DistanceResult = EDynamicRepresentationState::Culled;
    if (DistanceToViewer <= FullThreshold)
    {
        DistanceResult = EDynamicRepresentationState::FullActor;
    }
    else if (DistanceToViewer <= CullingThreshold)
    {
        DistanceResult = bEnableDynamicInstancing ? EDynamicRepresentationState::Instanced : EDynamicRepresentationState::FullActor;
    }

    if (OptimizationMode == EDynamicOptimizationMode::Hybrid)
    {
        if (ApproxScreenSize >= MinScreenSizeForFullActor)
        {
            return EDynamicRepresentationState::FullActor;
        }
        if (DistanceResult == EDynamicRepresentationState::Culled && ApproxScreenSize >= MinScreenSizeForInstanced && bEnableDynamicInstancing)
        {
            return EDynamicRepresentationState::Instanced;
        }
    }

    return DistanceResult;
}

void UDynamicInstanceComponent::ApplyStateTransition(EDynamicRepresentationState NewState)
{
    AActor* Owner = GetOwner();
    if (!Owner || !TargetMesh || NewState == CurrentState)
    {
        return;
    }

    if (NewState == EDynamicRepresentationState::FullActor && !bAllowRuntimeRestoration)
    {
        return;
    }
    if (CurrentState == EDynamicRepresentationState::FullActor && NewState != EDynamicRepresentationState::FullActor && !bAllowRuntimeConversion)
    {
        return;
    }

    if (!bHasSavedState)
    {
        bSavedTickEnabled = Owner->IsActorTickEnabled();
        bSavedMeshTickEnabled = TargetMesh->IsComponentTickEnabled();
        bSavedSimulatePhysics = TargetMesh->IsSimulatingPhysics();
        bSavedVisibility = TargetMesh->IsVisible();
        if (const USkeletalMeshComponent* Skel = GetTargetSkeletalMesh())
        {
            SavedAnimTickOption = static_cast<uint8>(Skel->VisibilityBasedAnimTickOption);
        }
        SavedMeshWorldTransform = TargetMesh->GetComponentTransform();
        bHasSavedState = true;
    }

    const bool bIsFullActor = (NewState == EDynamicRepresentationState::FullActor);
    TargetMesh->SetVisibility(bIsFullActor ? bSavedVisibility : false, false);

    if (USkeletalMeshComponent* Skel = GetTargetSkeletalMesh())
    {
        if (bIsFullActor)
        {
            Skel->VisibilityBasedAnimTickOption = static_cast<EVisibilityBasedAnimTickOption>(SavedAnimTickOption);
            Skel->SetComponentTickEnabled(bSavedMeshTickEnabled);
        }
        else
        {
            Skel->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
            Skel->SetComponentTickEnabled(false);
        }
    }

    if (Owner->HasAuthority() && bDisablePhysicsAndTickWhenNotReal)
    {
        if (bIsFullActor)
        {
            if (bSavedSimulatePhysics)
            {
                TargetMesh->SetSimulatePhysics(true);
            }
            if (bSavedTickEnabled)
            {
                Owner->SetActorTickEnabled(true);
            }
        }
        else
        {
            if (TargetMesh->IsSimulatingPhysics())
            {
                TargetMesh->SetSimulatePhysics(false);
            }
            Owner->SetActorTickEnabled(false);
        }
    }

    CurrentState = NewState;
}
