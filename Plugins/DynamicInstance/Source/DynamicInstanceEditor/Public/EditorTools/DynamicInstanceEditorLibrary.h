#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DynamicInstanceEditorLibrary.generated.h"

USTRUCT(BlueprintType)
struct DYNAMICINSTANCEEDITOR_API FDynamicInstanceAnalysisResult
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dynamic Instance")
    int32 EligibleActors = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dynamic Instance")
    int32 UniqueMeshGroups = 0;
};

/**
 * Editor batch-analysis and actor-setup utilities for DynamicInstance.
 */
UCLASS()
class DYNAMICINSTANCEEDITOR_API UDynamicInstanceEditorLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, CallInEditor, Category = "Dynamic Instance|Editor")
    static FDynamicInstanceAnalysisResult AnalyzeSelectedActors();

    UFUNCTION(BlueprintCallable, CallInEditor, Category = "Dynamic Instance|Editor")
    static int32 AddDynamicInstanceToSelectedActors();
};
