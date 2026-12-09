#include "DynamicInstanceEditorModule.h"
#include "Components/DynamicInstanceComponent.h"
#include "Visualizers/DynamicInstanceComponentVisualizer.h"
#include "UnrealEdGlobals.h"
#include "Editor/UnrealEdEngine.h"

void FDynamicInstanceEditorModule::StartupModule()
{
    if (GUnrealEd)
    {
        TSharedPtr<FComponentVisualizer> Visualizer = MakeShareable(new FDynamicInstanceComponentVisualizer());
        GUnrealEd->RegisterComponentVisualizer(UDynamicInstanceComponent::StaticClass()->GetFName(), Visualizer);
        Visualizer->OnRegister();
    }
}

void FDynamicInstanceEditorModule::ShutdownModule()
{
    if (GUnrealEd)
    {
        GUnrealEd->UnregisterComponentVisualizer(UDynamicInstanceComponent::StaticClass()->GetFName());
    }
}

IMPLEMENT_MODULE(FDynamicInstanceEditorModule, DynamicInstanceEditor)
