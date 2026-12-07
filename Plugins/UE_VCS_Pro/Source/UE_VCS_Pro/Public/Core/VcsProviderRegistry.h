// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IVcsProvider.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FOnActiveVcsProviderChanged, TSharedPtr<IVcsProvider>);

/**
 * Manages registered VCS backend providers and handles auto-detection and active provider switching
 */
class UE_VCS_PRO_API FVcsProviderRegistry
{
public:
	static FVcsProviderRegistry& Get();

	/** Register a provider implementation */
	void RegisterProvider(TSharedRef<IVcsProvider> Provider);

	/** Unregister a provider by name */
	void UnregisterProvider(FName ProviderName);

	/** Get all registered providers */
	TArray<TSharedPtr<IVcsProvider>> GetAllProviders() const;

	/** Get all providers that are available and detected for the current project */
	TArray<TSharedPtr<IVcsProvider>> GetAvailableProviders() const;

	/** Get the currently active provider */
	TSharedPtr<IVcsProvider> GetActiveProvider() const { return ActiveProvider; }

	/** Set the active provider by name (e.g. "Git", "Perforce", "Plastic") */
	bool SetActiveProvider(FName ProviderName);

	/** Find a registered provider by name */
	TSharedPtr<IVcsProvider> FindProvider(FName ProviderName) const;

	/** Automatically detect and initialize the best provider for the current project */
	void AutoDetectAndInitialize();

	/** Broadcasts when the active provider changes */
	FOnActiveVcsProviderChanged OnActiveProviderChanged;

private:
	FVcsProviderRegistry() = default;

	TMap<FName, TSharedRef<IVcsProvider>> RegisteredProviders;
	TSharedPtr<IVcsProvider> ActiveProvider;
};
