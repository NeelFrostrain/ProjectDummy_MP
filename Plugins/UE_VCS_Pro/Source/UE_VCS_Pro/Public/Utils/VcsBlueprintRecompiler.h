// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Automates loading and recompiling Blueprints that were modified during sync/pull operations
 */
class UE_VCS_PRO_API FVcsBlueprintRecompiler
{
public:
	/**
	 * Recompile Blueprints affected by recent file changes
	 *
	 * @param ModifiedFiles Array of modified file paths or package names
	 * @param OutSummary Formatted summary of compilation results
	 * @return Number of Blueprints successfully compiled
	 */
	static int32 RecompileBlueprints(const TArray<FString>& ModifiedFiles, FString& OutSummary);

	/**
	 * Recompiles all currently loaded Blueprints that have uncompiled modifications
	 */
	static int32 RecompileAllDirtyBlueprints(FString& OutSummary);
};
