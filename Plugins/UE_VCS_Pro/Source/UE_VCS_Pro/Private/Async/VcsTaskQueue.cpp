// Copyright CyronicStudio. All Rights Reserved.

#include "Async/VcsTaskQueue.h"
#include "Misc/IQueuedWork.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"

namespace VcsTaskQueueInternal
{
	class FVcsQueuedWork final : public IQueuedWork
	{
	public:
		explicit FVcsQueuedWork(TFunction<void()> InWork)
			: Work(MoveTemp(InWork))
		{
		}

		virtual void DoThreadedWork() override
		{
			if (Work)
			{
				Work();
			}
			delete this;
		}

		virtual void Abandon() override
		{
			// Ensure ActiveTaskCount and completion callbacks still run cleanly if abandoned
			if (Work)
			{
				Work();
			}
			delete this;
		}

	private:
		TFunction<void()> Work;
	};
}

FVcsTaskQueue& FVcsTaskQueue::Get()
{
	static FVcsTaskQueue Instance;
	return Instance;
}

FVcsTaskQueue::~FVcsTaskQueue()
{
	DrainAndShutdown(2.0);
}

void FVcsTaskQueue::EnsureThreadPool()
{
	FScopeLock Lock(&PoolInitLock);
	if (!ThreadPool && !bShuttingDown.Load())
	{
		ThreadPool = FQueuedThreadPool::Allocate();
		ThreadPool->Create(4, 256 * 1024, TPri_Normal, TEXT("UEVCSPro_TaskPool"));
	}
}

TSharedPtr<FCriticalSection> FVcsTaskQueue::GetOrCreateWorkspaceMutex(const FString& WorkspaceKey)
{
	FString NormalizedKey = WorkspaceKey.IsEmpty() ? TEXT("__default__") : WorkspaceKey;
	FPaths::NormalizeFilename(NormalizedKey);
	NormalizedKey.ToLowerInline();

	FScopeLock Lock(&WorkspaceMutexesLock);
	if (TSharedPtr<FCriticalSection>* Existing = WorkspaceMutexes.Find(NormalizedKey))
	{
		return *Existing;
	}
	TSharedPtr<FCriticalSection> NewMutex = MakeShared<FCriticalSection>();
	WorkspaceMutexes.Add(NormalizedKey, NewMutex);
	return NewMutex;
}

void FVcsTaskQueue::EnqueueTask(
	const FText& TaskName,
	TFunction<bool(TFunction<void(float, const FText&)>)> TaskFunction,
	TFunction<void(bool bSuccess)> OnComplete)
{
	if (bShuttingDown.Load())
	{
		if (OnComplete)
		{
			OnComplete(false);
		}
		return;
	}

	EnsureThreadPool();
	if (!ThreadPool)
	{
		if (OnComplete)
		{
			OnComplete(false);
		}
		return;
	}

	ActiveTaskCount.Increment();

	{
		FScopeLock Lock(&StateLock);
		CurrentTaskName = TaskName;
		CurrentProgress = 0.0f;
	}

	AsyncTask(ENamedThreads::GameThread, [this, TaskName]()
	{
		OnTaskProgress.Broadcast(TaskName, 0.0f);
	});

	ThreadPool->AddQueuedWork(new VcsTaskQueueInternal::FVcsQueuedWork(
		[this, TaskName, TaskFunction = MoveTemp(TaskFunction), OnComplete = MoveTemp(OnComplete)]()
		{
			auto ProgressCallback = [this, TaskName](float Pct, const FText& StatusText)
			{
				{
					FScopeLock Lock(&StateLock);
					CurrentProgress = Pct;
				}

				if (!bShuttingDown.Load())
				{
					AsyncTask(ENamedThreads::GameThread, [this, TaskName, Pct]()
					{
						OnTaskProgress.Broadcast(TaskName, Pct);
					});
				}
			};

			bool bSuccess = false;
			if (TaskFunction && !bShuttingDown.Load() && !bCancelRequested.Load())
			{
				bSuccess = TaskFunction(ProgressCallback);
			}

			ActiveTaskCount.Decrement();

			if (!bShuttingDown.Load())
			{
				AsyncTask(ENamedThreads::GameThread, [this, TaskName, bSuccess, OnComplete]()
				{
					{
						FScopeLock Lock(&StateLock);
						if (ActiveTaskCount.GetValue() == 0)
						{
							CurrentTaskName = FText::GetEmpty();
							CurrentProgress = 1.0f;
						}
					}

					OnTaskCompleted.Broadcast(TaskName, bSuccess);

					if (OnComplete)
					{
						OnComplete(bSuccess);
					}
				});
			}
		}
	));
}

void FVcsTaskQueue::EnqueueMutationTask(
	const FString& WorkspaceKey,
	const FText& TaskName,
	TFunction<EVcsTaskOutcome(FVcsTaskExecutionContext& Context, TFunction<void(float, const FText&)>)> TaskFunction,
	TFunction<void(EVcsTaskOutcome Outcome, const FVcsTaskExecutionContext& Context)> OnComplete)
{
	if (bShuttingDown.Load())
	{
		if (OnComplete)
		{
			FVcsTaskExecutionContext Ctx;
			Ctx.bCancelled = true;
			Ctx.ErrorMessage = TEXT("Task queue is shutting down.");
			OnComplete(EVcsTaskOutcome::Cancelled, Ctx);
		}
		return;
	}

	EnsureThreadPool();
	if (!ThreadPool)
	{
		if (OnComplete)
		{
			FVcsTaskExecutionContext Ctx;
			Ctx.ErrorMessage = TEXT("Background thread pool unavailable.");
			OnComplete(EVcsTaskOutcome::Failed, Ctx);
		}
		return;
	}

	TSharedPtr<FCriticalSection> WorkspaceMutex = GetOrCreateWorkspaceMutex(WorkspaceKey);
	ActiveTaskCount.Increment();

	{
		FScopeLock Lock(&StateLock);
		CurrentTaskName = TaskName;
		CurrentProgress = 0.0f;
	}

	AsyncTask(ENamedThreads::GameThread, [this, TaskName]()
	{
		OnTaskProgress.Broadcast(TaskName, 0.0f);
	});

	ThreadPool->AddQueuedWork(new VcsTaskQueueInternal::FVcsQueuedWork(
		[this, WorkspaceMutex, TaskName, TaskFunction = MoveTemp(TaskFunction), OnComplete = MoveTemp(OnComplete)]()
		{
			auto ProgressCallback = [this, TaskName](float Pct, const FText& StatusText)
			{
				{
					FScopeLock Lock(&StateLock);
					CurrentProgress = Pct;
				}

				if (!bShuttingDown.Load())
				{
					AsyncTask(ENamedThreads::GameThread, [this, TaskName, Pct]()
					{
						OnTaskProgress.Broadcast(TaskName, Pct);
					});
				}
			};

			FVcsTaskExecutionContext Context;
			Context.CancelFlag = &bCancelRequested;
			EVcsTaskOutcome Outcome = EVcsTaskOutcome::Failed;

			if (bShuttingDown.Load() || bCancelRequested.Load())
			{
				Outcome = EVcsTaskOutcome::Cancelled;
				Context.bCancelled = true;
				Context.ErrorMessage = TEXT("Operation cancelled.");
			}
			else if (TaskFunction)
			{
				FScopeLock MutationLock(WorkspaceMutex.Get());
				if (bShuttingDown.Load() || bCancelRequested.Load())
				{
					Outcome = EVcsTaskOutcome::Cancelled;
					Context.bCancelled = true;
					Context.ErrorMessage = TEXT("Operation cancelled.");
				}
				else
				{
					Outcome = TaskFunction(Context, ProgressCallback);
				}
			}

			ActiveTaskCount.Decrement();

			const bool bSuccess = (Outcome == EVcsTaskOutcome::Succeeded);
			if (!bShuttingDown.Load())
			{
				AsyncTask(ENamedThreads::GameThread, [this, TaskName, bSuccess, Outcome, Context, OnComplete]()
				{
					{
						FScopeLock Lock(&StateLock);
						if (ActiveTaskCount.GetValue() == 0)
						{
							CurrentTaskName = FText::GetEmpty();
							CurrentProgress = 1.0f;
						}
					}

					OnTaskCompleted.Broadcast(TaskName, bSuccess);

					if (OnComplete)
					{
						OnComplete(Outcome, Context);
					}
				});
			}
		}
	));
}

void FVcsTaskQueue::RequestCancelAll()
{
	bCancelRequested.Store(true);
}

void FVcsTaskQueue::DrainAndShutdown(double MaxWaitSeconds)
{
	bShuttingDown.Store(true);
	bCancelRequested.Store(true);

	const double StartTime = FPlatformTime::Seconds();
	while (ActiveTaskCount.GetValue() > 0 && (FPlatformTime::Seconds() - StartTime) < MaxWaitSeconds)
	{
		FPlatformProcess::Sleep(0.02f);
	}

	FScopeLock Lock(&PoolInitLock);
	if (ThreadPool)
	{
		ThreadPool->Destroy();
		delete ThreadPool;
		ThreadPool = nullptr;
	}
}

FText FVcsTaskQueue::GetCurrentTaskName() const
{
	FScopeLock Lock(&StateLock);
	return CurrentTaskName;
}

float FVcsTaskQueue::GetCurrentTaskProgress() const
{
	FScopeLock Lock(&StateLock);
	return CurrentProgress;
}
