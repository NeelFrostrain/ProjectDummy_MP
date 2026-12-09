#include "Visualizers/DynamicInstanceComponentVisualizer.h"
#include "Components/DynamicInstanceComponent.h"
#include "Components/MeshComponent.h"
#include "GameFramework/Actor.h"
#include "SceneManagement.h"

void FDynamicInstanceComponentVisualizer::DrawVisualization(const UActorComponent* Component, const FSceneView* View, FPrimitiveDrawInterface* PDI)
{
    const UDynamicInstanceComponent* Comp = Cast<UDynamicInstanceComponent>(Component);
    if (!Comp || !Comp->bShowOptimizationDebug || !PDI)
    {
        return;
    }

    const AActor* Owner = Comp->GetOwner();
    if (!Owner)
    {
        return;
    }

    const FVector Center = Comp->TargetMesh ? Comp->TargetMesh->GetComponentLocation() : Owner->GetActorLocation();
    DrawWireSphere(PDI, Center, FLinearColor::Green, Comp->ActualActorDistance, 24, SDPG_World);
    DrawWireSphere(PDI, Center, FLinearColor::Yellow, Comp->InstancingDistance, 24, SDPG_World);
    DrawWireSphere(PDI, Center, FLinearColor::Red, Comp->CullingDistance, 24, SDPG_World);
}
