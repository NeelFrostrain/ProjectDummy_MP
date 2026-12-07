// Copyright CyronicStudio. All Rights Reserved.

#include "Core/VcsProviderRegistry.h"
#include "Core/VcsSnapshotCache.h"
#include "Settings/UEVCSProSettings.h"

FVcsProviderRegistry& FVcsProviderRegistry::Get()
{
	static FVcsProviderRegistry Instance;
	return Instance;
}

void FVcsProviderRegistry::RegisterProvider(TSharedRef<IVcsProvider> Provider)
{
	FName ProviderName = Provider->GetProviderName();
	RegisteredProviders.Add(ProviderName, Provider);

	if (!ActiveProvider.IsValid() && Provider->IsAvailable())
	{
		ActiveProvider = Provider;
		ActiveProvider->Initialize();
	}
}

void FVcsProviderRegistry::UnregisterProvider(FName ProviderName)
{
	if (ActiveProvider.IsValid() && ActiveProvider->GetProviderName() == ProviderName)
	{
		ActiveProvider.Reset();
	}
	RegisteredProviders.Remove(ProviderName);
}

TArray<TSharedPtr<IVcsProvider>> FVcsProviderRegistry::GetAllProviders() const
{
	TArray<TSharedPtr<IVcsProvider>> List;
	for (const auto& Pair : RegisteredProviders)
	{
		List.Add(Pair.Value);
	}
	return List;
}

TArray<TSharedPtr<IVcsProvider>> FVcsProviderRegistry::GetAvailableProviders() const
{
	TArray<TSharedPtr<IVcsProvider>> List;
	for (const auto& Pair : RegisteredProviders)
	{
		if (Pair.Value->IsAvailable())
		{
			List.Add(Pair.Value);
		}
	}
	return List;
}

bool FVcsProviderRegistry::SetActiveProvider(FName ProviderName)
{
	TSharedRef<IVcsProvider>* Found = RegisteredProviders.Find(ProviderName);
	if (Found)
	{
		ActiveProvider = *Found;
		ActiveProvider->Initialize();
		FVcsSnapshotCache::Get().InvalidateAndBumpGeneration();
		OnActiveProviderChanged.Broadcast(ActiveProvider);
		return true;
	}
	return false;
}

TSharedPtr<IVcsProvider> FVcsProviderRegistry::FindProvider(FName ProviderName) const
{
	const TSharedRef<IVcsProvider>* Found = RegisteredProviders.Find(ProviderName);
	if (Found)
	{
		return *Found;
	}
	return nullptr;
}


void FVcsProviderRegistry::AutoDetectAndInitialize()
{
	const UUEVCSProSettings* Settings = GetDefault<UUEVCSProSettings>();
	FName PreferredName = NAME_None;
	if (Settings)
	{
		switch (Settings->PreferredBackend)
		{
		case EVcsBackendType::Git: PreferredName = FName("Git"); break;
		case EVcsBackendType::Perforce: PreferredName = FName("Perforce"); break;
		case EVcsBackendType::Plastic: PreferredName = FName("Plastic"); break;
		case EVcsBackendType::SVN: PreferredName = FName("SVN"); break;
		default: break;
		}
	}

	if (!PreferredName.IsNone())
	{
		TSharedPtr<IVcsProvider> Preferred = FindProvider(PreferredName);
		if (Preferred.IsValid() && Preferred->IsAvailable())
		{
			ActiveProvider = Preferred;
			ActiveProvider->Initialize();
			OnActiveProviderChanged.Broadcast(ActiveProvider);
			return;
		}
	}

	// Auto-detect first available
	for (const auto& Pair : RegisteredProviders)
	{
		if (Pair.Value->IsAvailable())
		{
			ActiveProvider = Pair.Value;
			ActiveProvider->Initialize();
			OnActiveProviderChanged.Broadcast(ActiveProvider);
			return;
		}
	}
}
