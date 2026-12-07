// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IVcsProvider.h"

/**
 * Utility for resolving source control conflicts and launching visual 3-way merge tools
 */
class UE_VCS_PRO_API FVcsMergeHelper
{
public:
	/**
	 * Launches an external 3-way merge tool (P4Merge, Beyond Compare, VS Code, KDiff3)
	 */
	static bool LaunchExternalMergeTool(
		const FString& BaseFile,
		const FString& LocalFile,
		const FString& RemoteFile,
		const FString& MergedFile
	);

	/**
	 * Resolves a conflict by accepting local changes ("Accept Mine")
	 */
	static bool ResolveAcceptMine(TSharedPtr<IVcsProvider> Provider, const FString& FilePath, FString& OutError);

	/**
	 * Resolves a conflict by accepting incoming remote changes ("Accept Theirs")
	 */
	static bool ResolveAcceptTheirs(TSharedPtr<IVcsProvider> Provider, const FString& FilePath, FString& OutError);
};
