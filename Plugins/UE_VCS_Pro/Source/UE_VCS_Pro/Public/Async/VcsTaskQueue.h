// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Async/Async.h"
#include "Misc/QueuedThreadPool.h"

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnVcsTaskProgressChanged, const FText& /* TaskName */, float /* ProgressPct */);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnVcsTaskCompleted, const FText& /* TaskName */, bool /* bSuccess */);

enum class EVcsTaskOutcome : uint8
{
	Succeeded,
	Failed,
	TimedOut,
	Cancelled
};

struct UE_VCS_PRO_API FVcsTaskExecutionContext
{
	const TAtomic<bool>* CancelFlag = nullptr;
	bool bTimedOut = false;
	bool bCancelled = false;
	bool bStateMayBePartiallyModified = false;
	FString ErrorMessage;

	bool IsCancelled() const
	{
		return (CancelFlag && CancelFlag->Load()) || bCancelled;
	}
};

/**
 * Manages bounded background asynchronous execution for VCS operations
 * with per-workspace mutation serialization, cancellation, and shutdown draining.
 */
class UE_VCS_PRO_API FVcsTaskQueue
{
public:
	static FVcsTaskQueue& Get();

	/**
	 * Run a read-only or general VCS task in the bounded background thread pool.
	 */
	void EnqueueTask(
		const FText& TaskName,
		TFunction<bool(TFunction<void(float, const FText&)>)> TaskFunction,
		TFunction<void(bool bSuccess)> OnComplete = nullptr
	);

	/**
	 * Run a mutating VCS task serialized per workspace key.
	 * Prevents overlapping writes to the same repository/workspace.
	 */
	void EnqueueMutationTask(
		const FString& WorkspaceKey,
		const FText& TaskName,
		TFunction<EVcsTaskOutcome(FVcsTaskExecutionContext& Context, TFunction<void(float, const FText&)>)> TaskFunction,
		TFunction<void(EVcsTaskOutcome Outcome, const FVcsTaskExecutionContext& Context)> OnComplete = nullptr
	);

	/** Request cancellation for all currently running/queued tasks */
	void RequestCancelAll();

	/** Drain active tasks and tear down the bounded thread pool on module shutdown */
	void DrainAndShutdown(double MaxWaitSeconds = 5.0);

	/** Check if there are any active background tasks running */
	bool IsBusy() const { return ActiveTaskCount.GetValue() > 0; }

	/** Current task name and progress */
	FText GetCurrentTaskName() const;
	float GetCurrentTaskProgress() const;

	FOnVcsTaskProgressChanged OnTaskProgress;
	FOnVcsTaskCompleted OnTaskCompleted;

private:
	FVcsTaskQueue() = default;
	~FVcsTaskQueue();

	void EnsureThreadPool();
	TSharedPtr<FCriticalSection> GetOrCreateWorkspaceMutex(const FString& WorkspaceKey);

	FQueuedThreadPool* ThreadPool = nullptr;
	FCriticalSection PoolInitLock;

	mutable FCriticalSection WorkspaceMutexesLock;
	TMap<FString, TSharedPtr<FCriticalSection>> WorkspaceMutexes;

	FThreadSafeCounter ActiveTaskCount;
	TAtomic<bool> bShuttingDown{ false };
	TAtomic<bool> bCancelRequested{ false };
	mutable FCriticalSection StateLock;
	FText CurrentTaskName;
	float CurrentProgress = 0.0f;
};
