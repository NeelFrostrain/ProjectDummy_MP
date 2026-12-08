#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Types/DynamicInstanceTypes.h"
#include "DynamicInstanceComponent.generated.h"

class UMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
class USkeletalMeshComponent;
class UInstancedStaticMeshComponent;

DECLARE_DYNAMIC_DELEGATE_RetVal_ThreeParams(EDynamicRepresentationState, FOnEvaluateDynamicState, AActor*, OwnerActor, float, DistanceToViewer, float, ScreenSize);

UCLASS(ClassGroup = (Performance), meta = (BlueprintSpawnableComponent))
class DYNAMICINSTANCE_API UDynamicInstanceComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UDynamicInstanceComponent();

    // --- General Settings ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "General Settings")
    bool bEnableOptimization = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "General Settings")
    bool bEnableDynamicInstancing = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "General Settings")
    bool bEnableDistanceOptimization = true;

    /** Displays Green (Full Actor), Yellow (Instanced), and Red (Culled) boundaries in Editor and PIE. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "General Settings")
    bool bShowOptimizationDebug = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "General Settings")
    EDynamicInstancingType InstancingType = EDynamicInstancingType::HISM;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "General Settings")
    EDynamicOptimizationMode OptimizationMode = EDynamicOptimizationMode::Distance;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "General Settings", meta = (ClampMin = "0.05"))
    float UpdateInterval = 0.25f;

    // --- Distance Settings ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Distance Settings", meta = (ClampMin = "50.0"))
    float ActualActorDistance = 1500.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Distance Settings", meta = (ClampMin = "100.0"))
    float InstancingDistance = 5000.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Distance Settings", meta = (ClampMin = "100.0"))
    float CullingDistance = 12000.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Distance Settings", meta = (ClampMin = "0.0"))
    float TransitionHysteresis = 200.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Distance Settings", meta = (ClampMin = "0.05"))
    float DistanceCheckInterval = 0.25f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Distance Settings|Screen Size", meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float MinScreenSizeForFullActor = 0.15f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Distance Settings|Screen Size", meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float MinScreenSizeForInstanced = 0.03f;

    // --- Custom / Manual Control ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Custom Optimization")
    bool bUseManualLevelOverride = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Custom Optimization", meta = (EditCondition = "bUseManualLevelOverride"))
    EDynamicRepresentationState ManualOptimizationLevel = EDynamicRepresentationState::FullActor;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Custom Optimization")
    float CustomParameterValue = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Custom Optimization")
    FOnEvaluateDynamicState OnEvaluateCustomState;

    // --- Advanced Settings ---
    /** Optional explicit mesh (Static or Skeletal) to manage. If null, finds the first UMeshComponent on the owner. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings")
    TObjectPtr<UMeshComponent> TargetMesh = nullptr;

    /** Optional static proxy mesh used when a USkeletalMeshComponent enters the Instanced state. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings")
    TObjectPtr<UStaticMesh> SkeletalProxyMesh = nullptr;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings")
    bool bPreserveOriginalTransform = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings")
    bool bPreserveMaterialOverrides = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings")
    bool bPreserveCustomPrimitiveData = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings")
    bool bPreserveCollisionSettings = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings")
    bool bAllowRuntimeConversion = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings")
    bool bAllowRuntimeRestoration = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings")
    bool bExcludeFromInstancing = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings")
    int32 CustomOptimizationPriority = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings|Gameplay Safety")
    bool bDisablePhysicsAndTickWhenNotReal = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings|Gameplay Safety")
    bool bKeepRealWhileMoving = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings|Gameplay Safety", meta = (EditCondition = "bKeepRealWhileMoving", ClampMin = "0.0"))
    float MinMovingSpeed = 10.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced Settings|Rendering")
    bool bCastShadowWhenInstanced = false;

    UFUNCTION(BlueprintCallable, Category = "Dynamic Instance")
    void SetOptimizationLevel(EDynamicRepresentationState NewLevel);

    UFUNCTION(BlueprintCallable, Category = "Dynamic Instance")
    void ClearOptimizationLevelOverride();

    UFUNCTION(BlueprintCallable, Category = "Dynamic Instance")
    void SetOptimizationDistance(float NewActualActorDistance);

    UFUNCTION(BlueprintPure, Category = "Dynamic Instance")
    EDynamicRepresentationState GetCurrentState() const { return CurrentState; }

    UFUNCTION(BlueprintCallable, Category = "Dynamic Instance")
    UMeshComponent* ResolveTargetMesh();

    UStaticMeshComponent* GetTargetStaticMesh() const;
    USkeletalMeshComponent* GetTargetSkeletalMesh() const;

    EDynamicRepresentationState EvaluateDesiredState(float DistanceToViewer, float ApproxScreenSize, bool bIsCameraVisible) const;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    friend class UDynamicInstanceSubsystem;

    EDynamicRepresentationState CurrentState = EDynamicRepresentationState::FullActor;
    bool bHasSavedState = false;
    bool bSavedTickEnabled = false;
    bool bSavedMeshTickEnabled = false;
    bool bSavedSimulatePhysics = false;
    bool bSavedVisibility = true;
    uint8 SavedAnimTickOption = 0;
    FTransform SavedMeshWorldTransform = FTransform::Identity;

    TWeakObjectPtr<UInstancedStaticMeshComponent> PooledISMC;
    int32 InstanceIndex = INDEX_NONE;
    FIntVector SpatialCell = FIntVector::ZeroValue;
    float NextCheckTime = 0.0f;

    void ApplyStateTransition(EDynamicRepresentationState NewState);
};
