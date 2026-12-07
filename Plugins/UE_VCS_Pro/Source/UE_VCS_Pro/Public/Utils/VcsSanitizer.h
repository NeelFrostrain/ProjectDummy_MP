// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/VcsTypes.h"

/**
 * Pre-submit Quality Gate and Asset Sanitizer.
 * Validates Blueprint compilation, fixes Object Redirectors, guards large binary LFS assets,
 * and checks dependency closures before allowing commits.
 */
class UE_VCS_PRO_API FVcsSanitizer
{
public:
	/**
	 * Runs all active pre-submit quality checks based on project settings.
	 *
	 * @param InFiles The list of files checked for submission
	 * @param AllPendingFiles All files in working copy (used for dependency closure checks)
	 * @return A result object containing success status and warning/error details
	 */
	static FVcsSanitizerResult RunPreSubmitSanitizer(
		const TArray<FVcsFileState>& InFiles,
		const TArray<FVcsFileState>& AllPendingFiles
	);

	/**
	 * Verify compilation of Blueprints in the submission list.
	 */
	static bool VerifyBlueprintCompilation(
		const TArray<FVcsFileState>& InFiles,
		TArray<FString>& OutErrors,
		TArray<FString>& OutWarnings
	);

	/**
	 * Fix up all Object Redirectors found in the project or within the submitted paths.
	 */
	static int32 FixupObjectRedirectors(
		const TArray<FVcsFileState>& InFiles,
		TArray<FString>& OutFixedRedirectors
	);

	/**
	 * Check for large binary files not tracked by Git LFS.
	 */
	static void CheckLargeFiles(
		const TArray<FVcsFileState>& InFiles,
		float SizeThresholdMB,
		TArray<FString>& OutLargeFiles
	);

	/**
	 * Check if any checked asset depends on an unselected modified/added asset.
	 */
	static void CheckDependencyClosures(
		const TArray<FVcsFileState>& CheckedFiles,
		const TArray<FVcsFileState>& AllPendingFiles,
		TArray<FString>& OutMissingDependencies
	);
};
