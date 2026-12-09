#include "EditorTools/DynamicInstanceEditorLibrary.h"
#include "Components/DynamicInstanceComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/Selection.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "ScopedTransaction.h"

FDynamicInstanceAnalysisResult UDynamicInstanceEditorLibrary::AnalyzeSelectedActors()
{
    FDynamicInstanceAnalysisResult Result;
    if (!GEditor)
    {
        return Result;
    }

    TSet<UStaticMesh*> UniqueMeshes;
    for (FSelectionIterator It(GEditor->GetSelectedActorIterator()); It; ++It)
    {
        AActor* Actor = Cast<AActor>(*It);
        if (!Actor) continue;

        if (UStaticMeshComponent* MeshComp = Actor->FindComponentByClass<UStaticMeshComponent>())
        {
            if (UStaticMesh* Mesh = MeshComp->GetStaticMesh())
            {
                ++Result.EligibleActors;
                UniqueMeshes.Add(Mesh);
            }
        }
    }

    Result.UniqueMeshGroups = UniqueMeshes.Num();
    return Result;
}

int32 UDynamicInstanceEditorLibrary::AddDynamicInstanceToSelectedActors()
{
    if (!GEditor)
    {
        return 0;
    }

    const FScopedTransaction Transaction(NSLOCTEXT("DynamicInstance", "AddDynamicInstance", "Add Dynamic Instance Component"));
    int32 AddedCount = 0;

    for (FSelectionIterator It(GEditor->GetSelectedActorIterator()); It; ++It)
    {
        AActor* Actor = Cast<AActor>(*It);
        if (!Actor || Actor->FindComponentByClass<UDynamicInstanceComponent>())
        {
            continue;
        }

        UMeshComponent* MeshComp = Actor->FindComponentByClass<UStaticMeshComponent>();
        if (!MeshComp)
        {
            MeshComp = Actor->FindComponentByClass<USkeletalMeshComponent>();
        }
        if (!MeshComp)
        {
            continue;
        }

        Actor->Modify();
        UDynamicInstanceComponent* NewComp = NewObject<UDynamicInstanceComponent>(Actor, TEXT("DynamicInstanceComponent"), RF_Transactional);
        NewComp->TargetMesh = MeshComp;
        Actor->AddInstanceComponent(NewComp);
        NewComp->OnComponentCreated();
        NewComp->RegisterComponent();
        ++AddedCount;
    }

    return AddedCount;
}
