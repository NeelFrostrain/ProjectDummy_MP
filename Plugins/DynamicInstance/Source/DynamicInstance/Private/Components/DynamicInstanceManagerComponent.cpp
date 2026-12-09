#include "Components/DynamicInstanceManagerComponent.h"
#include "Systems/DynamicInstanceSubsystem.h"
#include "Engine/World.h"

UDynamicInstanceManagerComponent::UDynamicInstanceManagerComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

FDynamicInstanceStats UDynamicInstanceManagerComponent::GetOptimizationStats() const
{
    if (const UWorld* World = GetWorld())
    {
        if (const UDynamicInstanceSubsystem* Subsystem = World->GetSubsystem<UDynamicInstanceSubsystem>())
        {
            return Subsystem->GetStats();
        }
    }
    return FDynamicInstanceStats();
}
