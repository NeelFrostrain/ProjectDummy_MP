#include "Systems/DynamicInstanceSubsystem.h"
#include "Components/DynamicInstanceComponent.h"
#include "Settings/DynamicInstanceSettings.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"

void UDynamicInstanceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
}

void UDynamicInstanceSubsystem::Deinitialize()
{
    RegisteredComponents.Empty();
    SpatialGrid.Empty();
    Pools.Empty();
    PoolHostActor = nullptr;
    Super::Deinitialize();
}

TStatId UDynamicInstanceSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UDynamicInstanceSubsystem, STATGROUP_Tickables);
}

bool UDynamicInstanceSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UDynamicInstanceSubsystem::RegisterComponent(UDynamicInstanceComponent* Comp)
{
    if (!Comp || !Comp->GetOwner())
    {
        return;
    }

    RegisteredComponents.AddUnique(Comp);

    const float CellSize = UDynamicInstanceSettings::Get()->SpatialCellSize;
    const FIntVector Cell = ComputeSpatialCell(Comp->GetOwner()->GetActorLocation(), CellSize);
    Comp->SpatialCell = Cell;
    SpatialGrid.FindOrAdd(Cell).AddUnique(Comp);
}

void UDynamicInstanceSubsystem::UnregisterComponent(UDynamicInstanceComponent* Comp)
{
    if (!Comp)
    {
        return;
    }

    if (Comp->CurrentState == EDynamicRepresentationState::Instanced)
    {
        RemoveFromPool(Comp);
    }
    if (Comp->CurrentState != EDynamicRepresentationState::FullActor)
    {
        Comp->ApplyStateTransition(EDynamicRepresentationState::FullActor);
    }

    if (TArray<TWeakObjectPtr<UDynamicInstanceComponent>>* CellList = SpatialGrid.Find(Comp->SpatialCell))
    {
        CellList->RemoveSingleSwap(Comp);
    }
    RegisteredComponents.RemoveSingleSwap(Comp);
}

FDynamicInstanceStats UDynamicInstanceSubsystem::GetStats() const
{
    FDynamicInstanceStats Stats;
    Stats.GroupCount = Pools.Num();

    for (const TWeakObjectPtr<UDynamicInstanceComponent>& WeakComp : RegisteredComponents)
    {
        if (const UDynamicInstanceComponent* Comp = WeakComp.Get())
        {
            ++Stats.TotalRegistered;
            switch (Comp->CurrentState)
            {
            case EDynamicRepresentationState::FullActor: ++Stats.FullActorCount; break;
            case EDynamicRepresentationState::Instanced: ++Stats.InstancedCount; break;
            case EDynamicRepresentationState::Culled:    ++Stats.CulledCount; break;
            }
        }
    }
    return Stats;
}

void UDynamicInstanceSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    if (RegisteredComponents.IsEmpty())
    {
        return;
    }

    TArray<FVector> ViewerLocs;
    TArray<FVector> ViewerForwards;
    GatherViewers(ViewerLocs, ViewerForwards);
    if (ViewerLocs.IsEmpty())
    {
        return;
    }

    const UDynamicInstanceSettings* Settings = UDynamicInstanceSettings::Get();
    const float Now = GetWorld()->GetTimeSeconds();
    const float CellSize = Settings->SpatialCellSize;
    const int32 MaxConversions = Settings->MaxConversionsPerFrame;
    const int32 MaxEvaluations = FMath::Min(Settings->MaxEvaluationsPerFrame, RegisteredComponents.Num());
    int32 ConversionsThisFrame = 0;

    // 1. Immediate proximity pass: check viewer's 3x3x3 spatial cells so nearby actors restore with zero latency.
    for (const FVector& ViewerLoc : ViewerLocs)
    {
        const FIntVector CenterCell = ComputeSpatialCell(ViewerLoc, CellSize);
        for (int32 dx = -1; dx <= 1; ++dx)
        {
            for (int32 dy = -1; dy <= 1; ++dy)
            {
                for (int32 dz = -1; dz <= 1; ++dz)
                {
                    if (TArray<TWeakObjectPtr<UDynamicInstanceComponent>>* CellList = SpatialGrid.Find(CenterCell + FIntVector(dx, dy, dz)))
                    {
                        for (int32 k = CellList->Num() - 1; k >= 0; --k)
                        {
                            if (UDynamicInstanceComponent* Comp = (*CellList)[k].Get())
                            {
                                EvaluateComponent(Comp, ViewerLocs, ViewerForwards, Now, CellSize, MaxConversions, ConversionsThisFrame);
                            }
                            else
                            {
                                CellList->RemoveAtSwap(k);
                            }
                        }
                    }
                }
            }
        }
    }

    // 2. Time-sliced round-robin pass across all registered components (handles 1000+ objects at constant cost).
    for (int32 Step = 0; Step < MaxEvaluations && !RegisteredComponents.IsEmpty(); ++Step)
    {
        if (EvaluationCursor >= RegisteredComponents.Num())
        {
            EvaluationCursor = 0;
        }

        UDynamicInstanceComponent* Comp = RegisteredComponents[EvaluationCursor].Get();
        if (!Comp || !IsValid(Comp->GetOwner()))
        {
            RegisteredComponents.RemoveAtSwap(EvaluationCursor);
            continue;
        }

        EvaluateComponent(Comp, ViewerLocs, ViewerForwards, Now, CellSize, MaxConversions, ConversionsThisFrame);
        ++EvaluationCursor;
    }
}

void UDynamicInstanceSubsystem::EvaluateComponent(
    UDynamicInstanceComponent* Comp,
    const TArray<FVector>& ViewerLocs,
    const TArray<FVector>& ViewerForwards,
    float Now,
    float CellSize,
    int32 MaxConversions,
    int32& ConversionsThisFrame)
{
    UMeshComponent* MeshComp = Comp->ResolveTargetMesh();
    if (!MeshComp)
    {
        return;
    }

    const FVector ActorLoc = MeshComp->GetComponentLocation();
    int32 NearestIdx = 0;
    const float Distance = ComputeMinDistance(ActorLoc, ViewerLocs, NearestIdx);

    if (Comp->bShowOptimizationDebug)
    {
        DrawRuntimeDebug(Comp, Distance);
    }

    if (Now < Comp->NextCheckTime)
    {
        return;
    }
    const float Interval = FMath::Max(0.05f, FMath::Min(Comp->UpdateInterval, Comp->DistanceCheckInterval));
    Comp->NextCheckTime = Now + Interval + FMath::FRandRange(0.0f, 0.05f);

    const FIntVector NewCell = ComputeSpatialCell(ActorLoc, CellSize);
    if (NewCell != Comp->SpatialCell)
    {
        if (TArray<TWeakObjectPtr<UDynamicInstanceComponent>>* OldList = SpatialGrid.Find(Comp->SpatialCell))
        {
            OldList->RemoveSingleSwap(Comp);
        }
        Comp->SpatialCell = NewCell;
        SpatialGrid.FindOrAdd(NewCell).AddUnique(Comp);
    }

    const float BoundsRadius = MeshComp->Bounds.SphereRadius;
    const float ApproxScreenSize = (Distance > 1.0f) ? FMath::Clamp((BoundsRadius * 2.0f) / Distance, 0.0f, 1.0f) : 1.0f;

    bool bCameraVisible = true;
    if (Comp->OptimizationMode == EDynamicOptimizationMode::CameraVisibility && ViewerForwards.IsValidIndex(NearestIdx))
    {
        const FVector ToActor = (ActorLoc - ViewerLocs[NearestIdx]).GetSafeNormal();
        bCameraVisible = FVector::DotProduct(ViewerForwards[NearestIdx], ToActor) > 0.1f;
    }

    const EDynamicRepresentationState Desired = Comp->EvaluateDesiredState(Distance, ApproxScreenSize, bCameraVisible);
    if (Desired != Comp->CurrentState)
    {
        if (Desired == EDynamicRepresentationState::FullActor || ConversionsThisFrame < MaxConversions)
        {
            TransitionComponentState(Comp, Desired);
            ++ConversionsThisFrame;
        }
    }
}

void UDynamicInstanceSubsystem::GatherViewers(TArray<FVector>& OutLocations, TArray<FVector>& OutForwards) const
{
    const UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }

    if (World->GetNetMode() != NM_Client)
    {
        for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
        {
            const APlayerController* PC = It->Get();
            if (!PC) continue;

            if (const APawn* Pawn = PC->GetPawn())
            {
                OutLocations.Add(Pawn->GetActorLocation());
                OutForwards.Add(Pawn->GetActorForwardVector());
            }
            else if (PC->IsLocalController())
            {
                FVector CamLoc;
                FRotator CamRot;
                PC->GetPlayerViewPoint(CamLoc, CamRot);
                OutLocations.Add(CamLoc);
                OutForwards.Add(CamRot.Vector());
            }
        }
    }
    else if (const APlayerController* LocalPC = World->GetFirstPlayerController())
    {
        FVector CamLoc;
        FRotator CamRot;
        LocalPC->GetPlayerViewPoint(CamLoc, CamRot);
        OutLocations.Add(CamLoc);
        OutForwards.Add(CamRot.Vector());
    }
}

float UDynamicInstanceSubsystem::ComputeMinDistance(const FVector& TargetLoc, const TArray<FVector>& ViewerLocs, int32& OutNearestIdx) const
{
    float MinDistSq = TNumericLimits<float>::Max();
    OutNearestIdx = 0;
    for (int32 i = 0; i < ViewerLocs.Num(); ++i)
    {
        const float DistSq = FVector::DistSquared(TargetLoc, ViewerLocs[i]);
        if (DistSq < MinDistSq)
        {
            MinDistSq = DistSq;
            OutNearestIdx = i;
        }
    }
    return FMath::Sqrt(MinDistSq);
}

FIntVector UDynamicInstanceSubsystem::ComputeSpatialCell(const FVector& Location, float CellSize) const
{
    return FIntVector(
        FMath::FloorToInt(Location.X / CellSize),
        FMath::FloorToInt(Location.Y / CellSize),
        FMath::FloorToInt(Location.Z / CellSize)
    );
}

FDynamicInstancePool& UDynamicInstanceSubsystem::GetOrCreatePool(const FDynamicInstanceGroupKey& Key, UStaticMesh* StaticMeshAsset, UMeshComponent* SourceMesh)
{
    if (FDynamicInstancePool* Existing = Pools.Find(Key))
    {
        if (IsValid(Existing->ISMC))
        {
            return *Existing;
        }
        Pools.Remove(Key);
    }

    UWorld* World = GetWorld();
    if (!IsValid(PoolHostActor))
    {
        FActorSpawnParameters SpawnParams;
        SpawnParams.ObjectFlags |= RF_Transient;
        PoolHostActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
        if (PoolHostActor)
        {
            USceneComponent* Root = NewObject<USceneComponent>(PoolHostActor, TEXT("DynamicInstancePoolRoot"));
            PoolHostActor->SetRootComponent(Root);
            Root->RegisterComponent();
        }
    }

    UInstancedStaticMeshComponent* ISMC = (Key.InstancingType == EDynamicInstancingType::HISM)
        ? NewObject<UHierarchicalInstancedStaticMeshComponent>(PoolHostActor)
        : NewObject<UInstancedStaticMeshComponent>(PoolHostActor);

    ISMC->SetStaticMesh(StaticMeshAsset);
    ISMC->SetCastShadow(Key.bCastShadow);
    ISMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    ISMC->SetMobility(EComponentMobility::Movable);
    ISMC->NumCustomDataFloats = Key.NumCustomDataFloats;

    for (int32 MatIdx = 0; MatIdx < Key.Materials.Num(); ++MatIdx)
    {
        if (UMaterialInterface* Mat = Key.Materials[MatIdx].Get())
        {
            ISMC->SetMaterial(MatIdx, Mat);
        }
    }

    ISMC->AttachToComponent(PoolHostActor->GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
    ISMC->RegisterComponent();

    FDynamicInstancePool NewPool;
    NewPool.ISMC = ISMC;
    return Pools.Add(Key, MoveTemp(NewPool));
}

void UDynamicInstanceSubsystem::AddToPool(UDynamicInstanceComponent* Comp)
{
    UMeshComponent* MeshComp = Comp->ResolveTargetMesh();
    if (!MeshComp)
    {
        return;
    }

    UStaticMesh* StaticMeshAsset = nullptr;
    if (const UStaticMeshComponent* StaticComp = Comp->GetTargetStaticMesh())
    {
        StaticMeshAsset = StaticComp->GetStaticMesh();
    }
    else if (Comp->GetTargetSkeletalMesh())
    {
        StaticMeshAsset = Comp->SkeletalProxyMesh;
    }

    // Skeletal meshes without a StaticMesh proxy still get pose-tick/physics disabled in Instanced state without ISMC entry.
    if (!StaticMeshAsset)
    {
        return;
    }

    FDynamicInstanceGroupKey Key;
    Key.Mesh = StaticMeshAsset;
    Key.bCastShadow = Comp->bCastShadowWhenInstanced;
    Key.InstancingType = Comp->InstancingType;
    Key.Mobility = static_cast<uint8>(MeshComp->Mobility);
    if (Comp->bPreserveCollisionSettings)
    {
        Key.CollisionProfileName = MeshComp->GetCollisionProfileName();
    }
    if (Comp->bPreserveCustomPrimitiveData)
    {
        Key.NumCustomDataFloats = MeshComp->GetCustomPrimitiveData().Data.Num();
    }
    if (Comp->bPreserveMaterialOverrides && Comp->GetTargetStaticMesh())
    {
        const int32 NumMats = MeshComp->GetNumMaterials();
        Key.Materials.Reserve(NumMats);
        for (int32 i = 0; i < NumMats; ++i)
        {
            Key.Materials.Add(MeshComp->GetMaterial(i));
        }
    }

    FDynamicInstancePool& Pool = GetOrCreatePool(Key, StaticMeshAsset, MeshComp);
    if (!IsValid(Pool.ISMC))
    {
        return;
    }

    const FTransform Xform = Comp->bPreserveOriginalTransform ? MeshComp->GetComponentTransform() : Comp->GetOwner()->GetActorTransform();
    const int32 NewIdx = Pool.ISMC->AddInstance(Xform, true);

    if (Comp->bPreserveCustomPrimitiveData && Key.NumCustomDataFloats > 0)
    {
        const TArray<float>& Data = MeshComp->GetCustomPrimitiveData().Data;
        for (int32 d = 0; d < Data.Num(); ++d)
        {
            Pool.ISMC->SetCustomDataValue(NewIdx, d, Data[d], false);
        }
        Pool.ISMC->MarkRenderStateDirty();
    }

    if (Pool.Entries.Num() <= NewIdx)
    {
        Pool.Entries.SetNum(NewIdx + 1);
    }
    Pool.Entries[NewIdx] = Comp;
    Comp->PooledISMC = Pool.ISMC;
    Comp->InstanceIndex = NewIdx;
}

void UDynamicInstanceSubsystem::RemoveFromPool(UDynamicInstanceComponent* Comp)
{
    UInstancedStaticMeshComponent* ISMC = Comp->PooledISMC.Get();
    const int32 Idx = Comp->InstanceIndex;

    if (IsValid(ISMC) && Idx != INDEX_NONE)
    {
        for (auto& Pair : Pools)
        {
            FDynamicInstancePool& Pool = Pair.Value;
            if (Pool.ISMC == ISMC && Pool.Entries.IsValidIndex(Idx))
            {
                const int32 LastIdx = Pool.Entries.Num() - 1;
                if (Idx != LastIdx)
                {
                    UDynamicInstanceComponent* Swapped = Pool.Entries[LastIdx].Get();
                    Pool.Entries[Idx] = Swapped;
                    if (Swapped)
                    {
                        Swapped->InstanceIndex = Idx;
                    }
                }
                Pool.Entries.Pop();
                ISMC->RemoveInstance(Idx);
                break;
            }
        }
    }

    Comp->PooledISMC = nullptr;
    Comp->InstanceIndex = INDEX_NONE;
}

void UDynamicInstanceSubsystem::TransitionComponentState(UDynamicInstanceComponent* Comp, EDynamicRepresentationState NewState)
{
    if (!Comp || Comp->CurrentState == NewState)
    {
        return;
    }

    if (Comp->CurrentState == EDynamicRepresentationState::Instanced)
    {
        RemoveFromPool(Comp);
    }

    Comp->ApplyStateTransition(NewState);

    if (Comp->CurrentState == EDynamicRepresentationState::Instanced)
    {
        AddToPool(Comp);
    }
}

void UDynamicInstanceSubsystem::DrawRuntimeDebug(const UDynamicInstanceComponent* Comp, float Distance) const
{
    const UWorld* World = GetWorld();
    const AActor* Owner = Comp->GetOwner();
    if (!World || !Owner)
    {
        return;
    }

    const FVector Center = Comp->TargetMesh ? Comp->TargetMesh->GetComponentLocation() : Owner->GetActorLocation();
    DrawDebugSphere(World, Center, Comp->ActualActorDistance, 20, FColor::Green, false, -1.0f, 0, 1.5f);
    DrawDebugSphere(World, Center, Comp->InstancingDistance, 20, FColor::Yellow, false, -1.0f, 0, 1.0f);
    DrawDebugSphere(World, Center, Comp->CullingDistance, 20, FColor::Red, false, -1.0f, 0, 1.0f);

    const TCHAR* StateLabel = TEXT("FullActor");
    FColor LabelColor = FColor::Green;
    if (Comp->CurrentState == EDynamicRepresentationState::Instanced)
    {
        StateLabel = TEXT("Instanced");
        LabelColor = FColor::Yellow;
    }
    else if (Comp->CurrentState == EDynamicRepresentationState::Culled)
    {
        StateLabel = TEXT("Culled");
        LabelColor = FColor::Red;
    }

    DrawDebugString(World, Center + FVector(0, 0, 60.0f),
        FString::Printf(TEXT("[%s] %.0f cm"), StateLabel, Distance), nullptr, LabelColor, 0.0f, true);
}
