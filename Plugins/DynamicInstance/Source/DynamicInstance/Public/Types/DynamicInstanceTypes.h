#pragma once

#include "CoreMinimal.h"
#include "DynamicInstanceTypes.generated.h"

class UStaticMesh;
class UMaterialInterface;
class UInstancedStaticMeshComponent;
class UDynamicInstanceComponent;

UENUM(BlueprintType)
enum class EDynamicRepresentationState : uint8
{
    FullActor UMETA(DisplayName = "Full Actor"),
    Instanced UMETA(DisplayName = "Instanced Mesh"),
    Culled    UMETA(DisplayName = "Culled")
};

UENUM(BlueprintType)
enum class EDynamicInstancingType : uint8
{
    HISM UMETA(DisplayName = "Hierarchical Instanced Static Mesh (HISM)"),
    ISM  UMETA(DisplayName = "Instanced Static Mesh (ISM)")
};

UENUM(BlueprintType)
enum class EDynamicOptimizationMode : uint8
{
    Distance         UMETA(DisplayName = "Distance"),
    ScreenSize       UMETA(DisplayName = "Screen Size"),
    CustomParameter  UMETA(DisplayName = "Custom Parameter"),
    CameraVisibility UMETA(DisplayName = "Camera Visibility"),
    Hybrid           UMETA(DisplayName = "Hybrid (Distance + Screen Size)")
};

USTRUCT(BlueprintType)
struct DYNAMICINSTANCE_API FDynamicInstanceStats
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dynamic Instance")
    int32 TotalRegistered = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dynamic Instance")
    int32 FullActorCount = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dynamic Instance")
    int32 InstancedCount = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dynamic Instance")
    int32 CulledCount = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dynamic Instance")
    int32 GroupCount = 0;
};

struct FDynamicInstanceGroupKey
{
    TWeakObjectPtr<UStaticMesh> Mesh;
    TArray<TWeakObjectPtr<UMaterialInterface>> Materials;
    FName CollisionProfileName = NAME_None;
    uint8 Mobility = 0;
    bool bCastShadow = false;
    EDynamicInstancingType InstancingType = EDynamicInstancingType::HISM;
    int32 NumCustomDataFloats = 0;

    bool operator==(const FDynamicInstanceGroupKey& Other) const
    {
        return Mesh == Other.Mesh
            && CollisionProfileName == Other.CollisionProfileName
            && Mobility == Other.Mobility
            && bCastShadow == Other.bCastShadow
            && InstancingType == Other.InstancingType
            && NumCustomDataFloats == Other.NumCustomDataFloats
            && Materials == Other.Materials;
    }
};

FORCEINLINE uint32 GetTypeHash(const FDynamicInstanceGroupKey& Key)
{
    uint32 Hash = GetTypeHash(Key.Mesh);
    Hash = HashCombine(Hash, GetTypeHash(Key.CollisionProfileName));
    Hash = HashCombine(Hash, GetTypeHash(Key.Mobility));
    Hash = HashCombine(Hash, GetTypeHash(Key.bCastShadow));
    Hash = HashCombine(Hash, GetTypeHash(static_cast<uint8>(Key.InstancingType)));
    Hash = HashCombine(Hash, GetTypeHash(Key.NumCustomDataFloats));
    for (const TWeakObjectPtr<UMaterialInterface>& Mat : Key.Materials)
    {
        Hash = HashCombine(Hash, GetTypeHash(Mat));
    }
    return Hash;
}
