// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "Framework/Commands/UICommandList.h"

class SDockTab;
class FSpawnTabArgs;

class FUE_VCS_ProModule : public IModuleInterface
{
public:
	static const FName UEVCSProTabName;
	static const FName UEVCSProSubmitTabName;

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** Open the UE-VCS-Pro Submit dialog as a window */
	void OpenSubmitDialog();

	/** Open or focus the docked Nomad Tab */
	void OpenWorkspaceTab();

	/** Trigger sync operation */
	void SyncRepository();

	/** Trigger push operation */
	void PushRepository();

private:
	void RegisterMenus();
	TSharedRef<SDockTab> SpawnUEVCSProTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnUEVCSProSubmitTab(const FSpawnTabArgs& Args);

	TSharedPtr<FUICommandList> PluginCommands;
};

