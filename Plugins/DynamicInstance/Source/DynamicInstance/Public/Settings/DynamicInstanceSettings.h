#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Types/DynamicInstanceTypes.h"
#include "DynamicInstanceSettings.generated.h"

/**
 * Global plugin defaults for DynamicInstance (Project Settings -> Plugins -> Dynamic Instance).
 */
UCLASS(Config = Engine, DefaultConfig, meta = (DisplayName = "Dynamic Instance"))
class DYNAMICINSTANCE_API UDynamicInstanceSettings : public UDeveloperSettings
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Config, Category = "General", meta = (ClampMin = "0.05"))
    float DefaultUpdateInterval = 0.25f;

    UPROPERTY(EditAnywhere, Config, Category = "General", meta = (ClampMin = "1"))
    int32 MaxEvaluationsPerFrame = 64;

    UPROPERTY(EditAnywhere, Config, Category = "General", meta = (ClampMin = "1"))
    int32 MaxConversionsPerFrame = 32;

    UPROPERTY(EditAnywhere, Config, Category = "General", meta = (ClampMin = "250.0"))
    float SpatialCellSize = 2000.0f;

    UPROPERTY(EditAnywhere, Config, Category = "Defaults")
    EDynamicInstancingType DefaultInstancingType = EDynamicInstancingType::HISM;

    UPROPERTY(EditAnywhere, Config, Category = "Defaults", meta = (ClampMin = "100.0"))
    float DefaultActualActorDistance = 1500.0f;

    UPROPERTY(EditAnywhere, Config, Category = "Defaults", meta = (ClampMin = "100.0"))
    float DefaultInstancingDistance = 5000.0f;

    UPROPERTY(EditAnywhere, Config, Category = "Defaults", meta = (ClampMin = "100.0"))
    float DefaultCullingDistance = 12000.0f;

    UPROPERTY(EditAnywhere, Config, Category = "Defaults", meta = (ClampMin = "0.0"))
    float DefaultTransitionHysteresis = 200.0f;

    static const UDynamicInstanceSettings* Get()
    {
        return GetDefault<UDynamicInstanceSettings>();
    }
};
