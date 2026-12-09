#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Types/DynamicInstanceTypes.h"
#include "DynamicInstanceManagerComponent.generated.h"

/**
 * Optional level/group manager component for monitoring shared instancing pools and stats.
 */
UCLASS(ClassGroup = (Performance), meta = (BlueprintSpawnableComponent))
class DYNAMICINSTANCE_API UDynamicInstanceManagerComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UDynamicInstanceManagerComponent();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dynamic Instance Manager")
    bool bShowOptimizationStats = false;

    UFUNCTION(BlueprintCallable, Category = "Dynamic Instance Manager")
    FDynamicInstanceStats GetOptimizationStats() const;
};
