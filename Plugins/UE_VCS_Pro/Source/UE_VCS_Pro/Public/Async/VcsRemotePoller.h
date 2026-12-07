// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/VcsTypes.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FOnVcsRemoteStatusUpdated, const FVcsStatus&);

/**
 * Background periodic poller for remote version control changes.
 * Periodically runs non-blocking fetches to keep ahead/behind and lock numbers accurate.
 */
class UE_VCS_PRO_API FVcsRemotePoller
{
public:
	static FVcsRemotePoller& Get();

	/** Start periodic polling ticker */
	void Start();

	/** Stop periodic polling ticker */
	void Stop();

	/** Trigger an immediate background fetch & status query */
	void PollNow();

	/** Broadcast delegate when new status is fetched */
	FOnVcsRemoteStatusUpdated OnRemoteStatusUpdated;

private:
	FVcsRemotePoller() = default;
	~FVcsRemotePoller();

	FTSTicker::FDelegateHandle TickerHandle;
	bool bIsPolling = false;
	int32 ConsecutiveFailures = 0;
	FDateTime NextAllowedPollTime = FDateTime::MinValue();

	bool OnTick(float DeltaTime);
};
