// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Webhook dispatcher and ticket URL resolver for Slack, Discord, Microsoft Teams, Jira, and GitHub
 */
class UE_VCS_PRO_API FVcsWebhookHelper
{
public:
	/**
	 * Send an asynchronous unlock request webhook notification to Slack / Teams / Discord
	 */
	static void SendUnlockRequestNotification(
		const FString& WebhookUrl,
		const FString& AssetPath,
		const FString& LockedBy,
		const FString& RequestedBy,
		TFunction<void(bool bSuccess)> OnComplete = nullptr
	);

	/**
	 * Resolves a ticket ID (e.g. UE-482) into a web browser URL
	 */
	static FString ResolveTicketUrl(const FString& TicketId, const FString& UrlTemplate);
};
