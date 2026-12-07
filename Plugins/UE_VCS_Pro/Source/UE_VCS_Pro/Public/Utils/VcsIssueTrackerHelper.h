// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Asynchronous issue tracker REST client for GitHub Issues and Jira
 */
class UE_VCS_PRO_API FVcsIssueTrackerHelper
{
public:
	DECLARE_DELEGATE_ThreeParams(FOnIssueFetched, bool /* bSuccess */, const FString& /* Title */, const FString& /* FormattedSummary */);

	/**
	 * Fetches issue title and formatted changelist token asynchronously
	 * @param IssueId E.g. "42", "UE-101", or full URL
	 * @param OnComplete Callback called on GameThread
	 */
	static void FetchIssueAsync(const FString& IssueId, FOnIssueFetched OnComplete);
};
