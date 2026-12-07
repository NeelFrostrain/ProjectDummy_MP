// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/VcsTypes.h"

struct FVcsLevelActorSummary
{
	FString ActorName;
	FString ActorClass;
	FVector Location = FVector::ZeroVector;
	int32 ComponentCount = 0;
};

/**
 * Engine for structured property inspection and visual Blueprint / Material diffing for Unreal Assets
 */
class UE_VCS_PRO_API FVcsAssetDiffEngine
{
public:
	/** Launch Unreal Engine's native visual asset diff editor against a specific historical revision */
	static bool LaunchVisualDiffAgainstRevision(const FString& InPackageOrFilePath, const FString& InRevision = TEXT("HEAD"));

	/** Launch Unreal Engine's native visual asset diff editor between two arbitrary revisions */
	static bool LaunchVisualDiffBetweenRevisions(
		const FString& InPackageOrFilePath,
		const FString& InOldRevision,
		const FString& InNewRevision,
		FString& OutError,
		const FString& InOldFilePath = FString()
	);

	/** Launch Unreal Engine's native visual asset diff editor against HEAD */
	static bool LaunchVisualDiff(const FString& InPackageOrFilePath);

	/** Compare UObject properties via reflection */
	static TArray<FString> CompareObjectProperties(UObject* OldObject, UObject* NewObject);

	/** Inspect level actors for map assets */
	static TArray<FVcsLevelActorSummary> InspectLevelActors(const FString& InPackageOrFilePath);

	/** Parse a World Partition __ExternalActors__ or __ExternalObjects__ path into readable MapName and ActorId */
	static bool TryParseExternalActorPath(
		const FString& InPath,
		FString& OutMapName,
		FString& OutActorId,
		bool& bOutIsExternalObject
	);

	/** Resolve readable actor label and class for an OFPA package using AssetRegistry (without forcing a world load) */
	static bool ResolveExternalActorMetadata(
		const FString& InPackageOrFilePath,
		FString& OutActorLabel,
		FString& OutActorClass,
		FString& OutActorGuid
	);

	/** Read-only World Partition / OFPA review across pending changes and optional base revision */
	static FVcsWorldPartitionReviewResult ReviewWorldPartitionChanges(
		const TArray<FVcsFileState>& PendingFiles,
		const TArray<FVcsFileState>* SelectedSubset = nullptr,
		const FString& BaseRevision = TEXT("HEAD")
	);
};
