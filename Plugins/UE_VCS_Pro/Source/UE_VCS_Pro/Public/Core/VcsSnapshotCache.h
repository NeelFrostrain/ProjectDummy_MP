// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IVcsProvider.h"
#include "Core/VcsTypes.h"

struct UE_VCS_PRO_API FVcsRepositorySnapshot
{
	uint64 Generation = 0;
	FName ProviderName = NAME_None;
	FString WorkspaceRoot;
	FVcsStatus Status;
	TArray<FVcsFileState> PendingFiles;
	TMap<FString, FString> RemoteLocks;
	FDateTime SnapshotTime = FDateTime::MinValue();
	FDateTime LocksUpdatedTime = FDateTime::MinValue();
	bool bLocksAvailable = false;
	FString LocksError;
	bool bIsValid = false;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnVcsSnapshotUpdated, const FVcsRepositorySnapshot& /* Snapshot */);

/**
 * Shared repository snapshot cache used by the dockable workspace and submit dialog.
 * Coalesces duplicate refresh requests, discards stale results across provider/workspace switches,
 * and refreshes remote lock ownership independently of local status.
 */
class UE_VCS_PRO_API FVcsSnapshotCache
{
public:
	static FVcsSnapshotCache& Get();

	/** Bump generation and invalidate cached state (call on provider or workspace switch) */
	uint64 InvalidateAndBumpGeneration();

	/** Current generation counter */
	uint64 GetCurrentGeneration() const { return CurrentGeneration.Load(); }

	/** Get a copy of the current cached snapshot (if any) */
	FVcsRepositorySnapshot GetCachedSnapshot() const;

	/**
	 * Request a repository snapshot refresh.
	 * Coalesces duplicate in-flight requests for the same provider & generation.
	 */
	void RequestRefresh(
		TSharedPtr<IVcsProvider> Provider,
		bool bForce,
		TFunction<void(const FVcsRepositorySnapshot&)> OnReady = nullptr,
		double MaxCacheAgeSeconds = 5.0
	);

	/**
	 * Refresh remote/LFS locks independently without blocking local status.
	 */
	void RequestLocksRefresh(TSharedPtr<IVcsProvider> Provider);

	FOnVcsSnapshotUpdated OnSnapshotUpdated;

private:
	FVcsSnapshotCache() = default;

	static void MergeLocksIntoFiles(
		const TMap<FString, FString>& Locks,
		const FString& CurrentUser,
		TArray<FVcsFileState>& InOutFiles
	);

	mutable FCriticalSection CacheLock;
	FVcsRepositorySnapshot CachedSnapshot;
	TAtomic<uint64> CurrentGeneration{ 1 };

	bool bRefreshInFlight = false;
	FName InFlightProviderName = NAME_None;
	uint64 InFlightGeneration = 0;
	TArray<TFunction<void(const FVcsRepositorySnapshot&)>> PendingCallbacks;

	bool bLocksRefreshInFlight = false;
};
