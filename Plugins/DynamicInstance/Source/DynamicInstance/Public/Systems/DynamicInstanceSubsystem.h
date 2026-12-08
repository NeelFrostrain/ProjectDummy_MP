#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Types/DynamicInstanceTypes.h"
#include "DynamicInstanceSubsystem.generated.h"

class UDynamicInstanceComponent;
class UInstancedStaticMeshComponent;
class UMeshComponent;
class UStaticMesh;
class AActor;

struct FDynamicInstancePool
{
    TObjectPtr<UInstancedStaticMeshComponent> ISMC = nullptr;
    TArray<TWeakObjectPtr<UDynamicInstanceComponent>> Entries;
};

/**
 * Centralized spatial-partitioned manager for all UDynamicInstanceComponent instances.
 * Evaluates distance/screen-size/visibility and batches conversions into shared HISM/ISM pools.
 */
UCLASS()
class DYNAMICINSTANCE_API UDynamicInstanceSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

    void RegisterComponent(UDynamicInstanceComponent* Comp);
    void UnregisterComponent(UDynamicInstanceComponent* Comp);

    UFUNCTION(BlueprintPure, Category = "Dynamic Instance")
    FDynamicInstanceStats GetStats() const;

private:
    TArray<TWeakObjectPtr<UDynamicInstanceComponent>> RegisteredComponents;
    TMap<FIntVector, TArray<TWeakObjectPtr<UDynamicInstanceComponent>>> SpatialGrid;
    TMap<FDynamicInstanceGroupKey, FDynamicInstancePool> Pools;
    TObjectPtr<AActor> PoolHostActor = nullptr;
    int32 EvaluationCursor = 0;

    void GatherViewers(TArray<FVector>& OutLocations, TArray<FVector>& OutForwards) const;
    float ComputeMinDistance(const FVector& TargetLoc, const TArray<FVector>& ViewerLocs, int32& OutNearestIdx) const;
    FIntVector ComputeSpatialCell(const FVector& Location, float CellSize) const;
    void EvaluateComponent(UDynamicInstanceComponent* Comp, const TArray<FVector>& ViewerLocs, const TArray<FVector>& ViewerForwards, float Now, float CellSize, int32 MaxConversions, int32& ConversionsThisFrame);

    FDynamicInstancePool& GetOrCreatePool(const FDynamicInstanceGroupKey& Key, UStaticMesh* StaticMeshAsset, UMeshComponent* SourceMesh);
    void AddToPool(UDynamicInstanceComponent* Comp);
    void RemoveFromPool(UDynamicInstanceComponent* Comp);
    void TransitionComponentState(UDynamicInstanceComponent* Comp, EDynamicRepresentationState NewState);
    void DrawRuntimeDebug(const UDynamicInstanceComponent* Comp, float Distance) const;
};
