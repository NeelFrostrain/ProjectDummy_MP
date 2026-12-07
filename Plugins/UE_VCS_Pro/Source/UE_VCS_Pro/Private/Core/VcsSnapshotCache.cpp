// Copyright CyronicStudio. All Rights Reserved.

#include "Core/VcsSnapshotCache.h"
#include "Async/VcsTaskQueue.h"
#include "Async/Async.h"
#include "Misc/ScopeLock.h"

FVcsSnapshotCache& FVcsSnapshotCache::Get()
{
	static FVcsSnapshotCache Instance;
	return Instance;
}

uint64 FVcsSnapshotCache::InvalidateAndBumpGeneration()
{
	FScopeLock Lock(&CacheLock);
	const uint64 NewGen = ++CurrentGeneration;
	CachedSnapshot = FVcsRepositorySnapshot();
	CachedSnapshot.Generation = NewGen;
	bRefreshInFlight = false;
	bLocksRefreshInFlight = false;
	PendingCallbacks.Reset();
	return NewGen;
}

FVcsRepositorySnapshot FVcsSnapshotCache::GetCachedSnapshot() const
{
	FScopeLock Lock(&CacheLock);
	return CachedSnapshot;
}

void FVcsSnapshotCache::MergeLocksIntoFiles(
	const TMap<FString, FString>& Locks,
	const FString& CurrentUser,
	TArray<FVcsFileState>& InOutFiles)
{
	if (Locks.Num() == 0)
	{
		return;
	}

	for (FVcsFileState& File : InOutFiles)
	{
		if (const FString* FoundOwner = Locks.Find(File.RelativeFilePath))
		{
			File.bIsLocked = true;
			File.LockOwner = *FoundOwner;
			if (!CurrentUser.IsEmpty() && !FoundOwner->Equals(CurrentUser, ESearchCase::IgnoreCase))
			{
				File.Status = EVcsFileStatus::LockedByOther;
			}
		}
	}
}

void FVcsSnapshotCache::RequestRefresh(
	TSharedPtr<IVcsProvider> Provider,
	bool bForce,
	TFunction<void(const FVcsRepositorySnapshot&)> OnReady,
	double MaxCacheAgeSeconds)
{
	if (!Provider.IsValid())
	{
		if (OnReady)
		{
			OnReady(FVcsRepositorySnapshot());
		}
		return;
	}

	const FName ProviderName = Provider->GetProviderName();
	uint64 TaskGeneration = 0;

	{
		FScopeLock Lock(&CacheLock);
		const uint64 ActiveGen = CurrentGeneration.Load();

		if (!bForce && CachedSnapshot.bIsValid && CachedSnapshot.Generation == ActiveGen && CachedSnapshot.ProviderName == ProviderName)
		{
			const double AgeSeconds = (FDateTime::UtcNow() - CachedSnapshot.SnapshotTime).GetTotalSeconds();
			if (AgeSeconds >= 0.0 && AgeSeconds <= MaxCacheAgeSeconds)
			{
				FVcsRepositorySnapshot Copy = CachedSnapshot;
				if (OnReady)
				{
					OnReady(Copy);
				}
				return;
			}
		}

		if (bRefreshInFlight && InFlightGeneration == ActiveGen && InFlightProviderName == ProviderName)
		{
			if (OnReady)
			{
				PendingCallbacks.Add(MoveTemp(OnReady));
			}
			return;
		}

		bRefreshInFlight = true;
		InFlightProviderName = ProviderName;
		InFlightGeneration = ActiveGen;
		TaskGeneration = ActiveGen;
		if (OnReady)
		{
			PendingCallbacks.Add(MoveTemp(OnReady));
		}
	}

	FVcsTaskQueue::Get().EnqueueTask(
		NSLOCTEXT("VcsSnapshotCache", "RefreshingSnapshot", "Refreshing repository status..."),
		[this, Provider, ProviderName, TaskGeneration](TFunction<void(float, const FText&)> Progress)
		{
			if (CurrentGeneration.Load() != TaskGeneration)
			{
				return false;
			}

			Progress(0.3f, NSLOCTEXT("VcsSnapshotCache", "QueryingSnapshot", "Querying repository snapshot..."));
			FVcsStatus Status;
			TArray<FVcsFileState> Files;
			Provider->GetRepositorySnapshot(Status, Files);

			if (CurrentGeneration.Load() != TaskGeneration)
			{
				// Stale result after provider/workspace switch — discard
				return false;
			}

			TArray<TFunction<void(const FVcsRepositorySnapshot&)>> CallbacksToRun;
			FVcsRepositorySnapshot SnapshotToBroadcast;

			{
				FScopeLock Lock(&CacheLock);
				if (CurrentGeneration.Load() != TaskGeneration)
				{
					return false;
				}

				if (CachedSnapshot.Generation == TaskGeneration && CachedSnapshot.ProviderName == ProviderName && CachedSnapshot.bLocksAvailable)
				{
					MergeLocksIntoFiles(CachedSnapshot.RemoteLocks, Status.UserName, Files);
				}

				CachedSnapshot.Generation = TaskGeneration;
				CachedSnapshot.ProviderName = ProviderName;
				CachedSnapshot.WorkspaceRoot = Status.RepoRoot;
				CachedSnapshot.Status = MoveTemp(Status);
				CachedSnapshot.PendingFiles = MoveTemp(Files);
				CachedSnapshot.SnapshotTime = FDateTime::UtcNow();
				CachedSnapshot.bIsValid = true;

				bRefreshInFlight = false;
				CallbacksToRun = MoveTemp(PendingCallbacks);
				PendingCallbacks.Reset();
				SnapshotToBroadcast = CachedSnapshot;
			}

			AsyncTask(ENamedThreads::GameThread, [this, TaskGeneration, SnapshotToBroadcast, Callbacks = MoveTemp(CallbacksToRun)]()
			{
				if (CurrentGeneration.Load() != TaskGeneration)
				{
					return;
				}
				for (const auto& Cb : Callbacks)
				{
					if (Cb)
					{
						Cb(SnapshotToBroadcast);
					}
				}
				OnSnapshotUpdated.Broadcast(SnapshotToBroadcast);
			});

			// Refresh remote locks independently so slow/offline lock services never block local status
			RequestLocksRefresh(Provider);

			return true;
		}
	);
}

void FVcsSnapshotCache::RequestLocksRefresh(TSharedPtr<IVcsProvider> Provider)
{
	if (!Provider.IsValid())
	{
		return;
	}

	const FName ProviderName = Provider->GetProviderName();
	uint64 TaskGeneration = 0;

	{
		FScopeLock Lock(&CacheLock);
		if (bLocksRefreshInFlight)
		{
			return;
		}
		bLocksRefreshInFlight = true;
		TaskGeneration = CurrentGeneration.Load();
	}

	FVcsTaskQueue::Get().EnqueueTask(
		NSLOCTEXT("VcsSnapshotCache", "RefreshingLocks", "Checking remote file locks..."),
		[this, Provider, ProviderName, TaskGeneration](TFunction<void(float, const FText&)> Progress)
		{
			if (CurrentGeneration.Load() != TaskGeneration)
			{
				return false;
			}

			TMap<FString, FString> Locks = Provider->GetLockedFiles();

			FVcsRepositorySnapshot UpdatedSnapshot;
			bool bShouldBroadcast = false;

			{
				FScopeLock Lock(&CacheLock);
				bLocksRefreshInFlight = false;
				if (CurrentGeneration.Load() != TaskGeneration || !CachedSnapshot.bIsValid || CachedSnapshot.ProviderName != ProviderName)
				{
					return false;
				}

				CachedSnapshot.RemoteLocks = MoveTemp(Locks);
				CachedSnapshot.LocksUpdatedTime = FDateTime::UtcNow();
				CachedSnapshot.bLocksAvailable = true;
				CachedSnapshot.LocksError.Empty();

				MergeLocksIntoFiles(CachedSnapshot.RemoteLocks, CachedSnapshot.Status.UserName, CachedSnapshot.PendingFiles);
				UpdatedSnapshot = CachedSnapshot;
				bShouldBroadcast = (CachedSnapshot.RemoteLocks.Num() > 0);
			}

			if (bShouldBroadcast)
			{
				AsyncTask(ENamedThreads::GameThread, [this, TaskGeneration, UpdatedSnapshot]()
				{
					if (CurrentGeneration.Load() == TaskGeneration)
					{
						OnSnapshotUpdated.Broadcast(UpdatedSnapshot);
					}
				});
			}

			return true;
		}
	);
}
