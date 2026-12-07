// Copyright CyronicStudio. All Rights Reserved.

#include "Async/VcsRemotePoller.h"
#include "Core/VcsProviderRegistry.h"
#include "Core/VcsSnapshotCache.h"
#include "Providers/GitVcsProvider.h"
#include "Async/VcsTaskQueue.h"
#include "Settings/UEVCSProSettings.h"
#include "Containers/Ticker.h"
#include "Async/Async.h"

FVcsRemotePoller& FVcsRemotePoller::Get()
{
	static FVcsRemotePoller Instance;
	return Instance;
}

FVcsRemotePoller::~FVcsRemotePoller()
{
	Stop();
}

void FVcsRemotePoller::Start()
{
	if (TickerHandle.IsValid())
	{
		return;
	}

	// Poll every 5 minutes (300 seconds)
	float PollInterval = 300.0f;
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateRaw(this, &FVcsRemotePoller::OnTick),
		PollInterval
	);
}

void FVcsRemotePoller::Stop()
{
	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
}

bool FVcsRemotePoller::OnTick(float DeltaTime)
{
	if (FDateTime::UtcNow() >= NextAllowedPollTime)
	{
		PollNow();
	}
	return true; // Keep ticking
}

void FVcsRemotePoller::PollNow()
{
	if (bIsPolling)
	{
		return;
	}

	TSharedPtr<IVcsProvider> Provider = FVcsProviderRegistry::Get().GetActiveProvider();
	if (!Provider.IsValid() || !Provider->IsAvailable())
	{
		return;
	}

	bIsPolling = true;
	const uint64 PollGeneration = FVcsSnapshotCache::Get().GetCurrentGeneration();

	FVcsTaskQueue::Get().EnqueueTask(
		NSLOCTEXT("VcsRemotePoller", "FetchingRemote", "Polling remote VCS status..."),
		[this, Provider, PollGeneration](TFunction<void(float, const FText&)> Progress)
		{
			bool bFetchOk = true;
			if (Provider->GetBackendType() == EVcsBackendType::Git)
			{
				TSharedPtr<FGitVcsProvider> GitProvider = StaticCastSharedPtr<FGitVcsProvider>(Provider);
				FString StdOut, StdErr;
				int32 Ret = 0;
				bFetchOk = GitProvider->RunGitCommand(TEXT("fetch --quiet"), StdOut, StdErr, Ret, 20) && Ret == 0;
			}

			if (FVcsSnapshotCache::Get().GetCurrentGeneration() != PollGeneration)
			{
				AsyncTask(ENamedThreads::GameThread, [this]() { bIsPolling = false; });
				return false;
			}

			FVcsStatus NewStatus = Provider->GetStatus();

			AsyncTask(ENamedThreads::GameThread, [this, Provider, PollGeneration, bFetchOk, NewStatus]()
			{
				bIsPolling = false;
				if (!bFetchOk)
				{
					ConsecutiveFailures = FMath::Min(ConsecutiveFailures + 1, 6);
					const double BackoffMinutes = FMath::Pow(2.0, static_cast<double>(ConsecutiveFailures));
					NextAllowedPollTime = FDateTime::UtcNow() + FTimespan::FromMinutes(BackoffMinutes);
				}
				else
				{
					ConsecutiveFailures = 0;
					NextAllowedPollTime = FDateTime::MinValue();
				}

				if (FVcsSnapshotCache::Get().GetCurrentGeneration() == PollGeneration)
				{
					OnRemoteStatusUpdated.Broadcast(NewStatus);
					FVcsSnapshotCache::Get().RequestRefresh(Provider, true);
				}
			});

			return bFetchOk;
		}
	);
}
