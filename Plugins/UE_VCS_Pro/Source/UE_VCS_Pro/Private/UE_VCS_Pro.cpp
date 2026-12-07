// Copyright CyronicStudio. All Rights Reserved.

#include "UE_VCS_Pro.h"
#include "UI/UEVCSProStyle.h"
#include "UI/UEVCSProCommands.h"
#include "UI/SVcsSubmitDialog.h"
#include "UI/UEVCSProContentBrowserExtensions.h"
#include "Core/VcsMemoryLogger.h"
#include "Core/VcsProviderRegistry.h"
#include "Providers/GitVcsProvider.h"
#include "Providers/PerforceVcsProvider.h"
#include "Providers/PlasticVcsProvider.h"
#include "Providers/SvnVcsProvider.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Docking/SDockTab.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"
#include "ToolMenus.h"
#include "Async/VcsTaskQueue.h"
#include "ISourceControlModule.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "FUE_VCS_ProModule"

const FName FUE_VCS_ProModule::UEVCSProTabName(TEXT("UEVCSPro_Workspace"));
const FName FUE_VCS_ProModule::UEVCSProSubmitTabName(TEXT("UEVCSPro_Submit"));

#include "UI/SVcsWorkspaceWidget.h"
#include "Async/VcsRemotePoller.h"

void FUE_VCS_ProModule::StartupModule()
{
	// 1. Initialize style
	FUEVCSProStyle::Initialize();
	FUEVCSProStyle::ReloadTextures();

	// 2. Register backend providers
	FVcsProviderRegistry::Get().RegisterProvider(MakeShared<FGitVcsProvider>());
	FVcsProviderRegistry::Get().RegisterProvider(MakeShared<FPerforceVcsProvider>());
	FVcsProviderRegistry::Get().RegisterProvider(MakeShared<FPlasticVcsProvider>());
	FVcsProviderRegistry::Get().RegisterProvider(MakeShared<FSvnVcsProvider>());
	FVcsProviderRegistry::Get().AutoDetectAndInitialize();

	// 3. Register UI commands
	FUEVCSProCommands::Register();

	PluginCommands = MakeShared<FUICommandList>();

	PluginCommands->MapAction(
		FUEVCSProCommands::Get().OpenSubmitWindow,
		FExecuteAction::CreateRaw(this, &FUE_VCS_ProModule::OpenSubmitDialog),
		FCanExecuteAction()
	);
	PluginCommands->MapAction(
		FUEVCSProCommands::Get().OpenWorkspaceTab,
		FExecuteAction::CreateRaw(this, &FUE_VCS_ProModule::OpenWorkspaceTab),
		FCanExecuteAction()
	);
	PluginCommands->MapAction(
		FUEVCSProCommands::Get().SyncRepository,
		FExecuteAction::CreateRaw(this, &FUE_VCS_ProModule::SyncRepository),
		FCanExecuteAction()
	);
	PluginCommands->MapAction(
		FUEVCSProCommands::Get().PushRepository,
		FExecuteAction::CreateRaw(this, &FUE_VCS_ProModule::PushRepository),
		FCanExecuteAction()
	);

	// 4. Register Nomad Dockable Tab Spawners
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		UEVCSProTabName,
		FOnSpawnTab::CreateRaw(this, &FUE_VCS_ProModule::SpawnUEVCSProTab)
	)
	.SetDisplayName(LOCTEXT("UEVCSProTabDisplayName", "UE-VCS-Pro Version Control"))
	.SetTooltipText(LOCTEXT("UEVCSProTabTooltip", "Open the unified UE-VCS-Pro version control workspace tab"))
	.SetGroup(WorkspaceMenu::GetMenuStructure().GetDeveloperToolsMiscCategory())
	.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.StatusIcon.On"));

	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		UEVCSProSubmitTabName,
		FOnSpawnTab::CreateRaw(this, &FUE_VCS_ProModule::SpawnUEVCSProSubmitTab)
	)
	.SetDisplayName(LOCTEXT("UEVCSProSubmitTabDisplayName", "UE-VCS-Pro Submit Changes"))
	.SetTooltipText(LOCTEXT("UEVCSProSubmitTabTooltip", "Open the UE-VCS-Pro Submit Changes window tab"))
	.SetGroup(WorkspaceMenu::GetMenuStructure().GetDeveloperToolsMiscCategory())
	.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.CheckIn"));

	// 5. Register ToolMenus integration
	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FUE_VCS_ProModule::RegisterMenus));

	// 6. Ensure memory.md exists
	FVcsMemoryLogger::Get().EnsureMemoryFileExists();

	// 7. Start background remote poller
	FVcsRemotePoller::Get().Start();
}

void FUE_VCS_ProModule::ShutdownModule()
{
	FVcsRemotePoller::Get().Stop();
	FVcsTaskQueue::Get().DrainAndShutdown(5.0);

	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(UEVCSProTabName);
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(UEVCSProSubmitTabName);

	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);

	FUEVCSProStyle::Shutdown();
	FUEVCSProCommands::Unregister();
	PluginCommands.Reset();
}

TSharedRef<SDockTab> FUE_VCS_ProModule::SpawnUEVCSProTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		.Label(LOCTEXT("UEVCSProTabTitle", "UE-VCS-Pro Workspace"))
		[
			SNew(SVcsWorkspaceWidget)
		];
}

TSharedRef<SDockTab> FUE_VCS_ProModule::SpawnUEVCSProSubmitTab(const FSpawnTabArgs& Args)
{
	TSharedPtr<IVcsProvider> Active = FVcsProviderRegistry::Get().GetActiveProvider();
	if (!Active.IsValid())
	{
		FVcsProviderRegistry::Get().AutoDetectAndInitialize();
		Active = FVcsProviderRegistry::Get().GetActiveProvider();
	}

	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		.Label(LOCTEXT("UEVCSProSubmitTabTitle", "UE-VCS-Pro Submit"))
		[
			SNew(SVcsSubmitDialog)
			.Provider(Active)
		];
}

void FUE_VCS_ProModule::OpenWorkspaceTab()
{
	FGlobalTabmanager::Get()->TryInvokeTab(UEVCSProTabName);
}

void FUE_VCS_ProModule::OpenSubmitDialog()
{
	SVcsSubmitDialog::OpenDialog();
}

void FUE_VCS_ProModule::SyncRepository()
{
	TSharedPtr<IVcsProvider> Active = FVcsProviderRegistry::Get().GetActiveProvider();
	if (!Active.IsValid())
	{
		return;
	}

	SVcsSubmitDialog::ExecuteSafeSync(Active);
}

void FUE_VCS_ProModule::PushRepository()
{
	TSharedPtr<IVcsProvider> Active = FVcsProviderRegistry::Get().GetActiveProvider();
	if (!Active.IsValid() || !Active->GetCapabilities().bSupportsPush)
	{
		return;
	}

	FVcsTaskQueue::Get().EnqueueTask(
		LOCTEXT("PushingRepoTask", "Pushing local commits to remote..."),
		[Active](TFunction<void(float, const FText&)> Progress)
		{
			Progress(0.3f, LOCTEXT("PushingCommits", "Pushing local commits..."));
			FString Msg;
			const bool bSuccess = Active->Push(Msg);

			AsyncTask(ENamedThreads::GameThread, [bSuccess, Msg]()
			{
				FNotificationInfo Info(FText::FromString(FString::Printf(TEXT("UE-VCS-Pro Push: %s"), *Msg)));
				Info.bFireAndForget = true;
				Info.FadeOutDuration = 2.0f;
				Info.ExpireDuration = bSuccess ? 4.0f : 7.0f;
				FSlateNotificationManager::Get().AddNotification(Info);
			});
			return bSuccess;
		}
	);
}

void FUE_VCS_ProModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);

	// 1. Level Editor Main Top Toolbar (User Section right next to Play / Platforms)
	{
		UToolMenu* ToolbarMenu = UToolMenus::Get()->ExtendMenu("LevelEditor.LevelEditorToolBar.User");
		if (ToolbarMenu)
		{
			FToolMenuSection& Section = ToolbarMenu->FindOrAddSection("UEVCSProToolbarSection");

			FToolMenuEntry ComboButtonEntry = FToolMenuEntry::InitComboButton(
				"UEVCSProToolbarCombo",
				FUIAction(
					FExecuteAction::CreateRaw(this, &FUE_VCS_ProModule::OpenSubmitDialog)
				),
				FNewToolMenuChoice(FNewToolMenuDelegate::CreateLambda([this](UToolMenu* InMenu)
				{
					FToolMenuSection& DropdownSection = InMenu->AddSection("UEVCSProToolbarActions", LOCTEXT("ToolbarActionsHeading", "UE-VCS-Pro Actions"));
					DropdownSection.AddMenuEntryWithCommandList(
						FUEVCSProCommands::Get().OpenSubmitWindow,
						PluginCommands,
						LOCTEXT("OpenSubmitLabel", "Submit Changes / Workspace..."),
						LOCTEXT("OpenSubmitTooltip", "Open the unified UE-VCS-Pro Submit dialog and Workspace (Ctrl+Shift+S)"),
						FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.StatusIcon.On")
					);
					DropdownSection.AddSeparator("VCSOpsSeparator");
					DropdownSection.AddMenuEntryWithCommandList(
						FUEVCSProCommands::Get().SyncRepository,
						PluginCommands,
						LOCTEXT("SyncRepoLabel", "Sync / Pull Remote"),
						LOCTEXT("SyncRepoTooltip", "Pull latest commits from remote repository"),
						FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Refresh")
					);
					DropdownSection.AddMenuEntryWithCommandList(
						FUEVCSProCommands::Get().PushRepository,
						PluginCommands,
						LOCTEXT("PushRepoLabel", "Push to Remote"),
						LOCTEXT("PushRepoTooltip", "Push local commits to remote repository"),
						FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.CheckIn")
					);
				})),
				LOCTEXT("UEVCSProToolbarButtonLabel", "UE-VCS-Pro"),
				LOCTEXT("UEVCSProToolbarButtonTooltip", "UE-VCS-Pro Version Control (Click to Submit Changes, or use dropdown for Workspace, Sync & Push)"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.StatusIcon.On")
			);
			Section.AddEntry(ComboButtonEntry);
		}
	}

	// 2. Revision Control Menu on Top Level Editor Toolbar
	{
		UToolMenu* SourceControlMenu = UToolMenus::Get()->ExtendMenu("LevelEditor.LevelEditorToolBar.SourceControl");
		if (SourceControlMenu)
		{
			FToolMenuSection& Section = SourceControlMenu->FindOrAddSection("UEVCSProSection", LOCTEXT("UEVCSProSectionLabel", "UE-VCS-Pro"));
			Section.AddMenuEntryWithCommandList(
				FUEVCSProCommands::Get().OpenSubmitWindow,
				PluginCommands,
				LOCTEXT("RCSubmitLabel", "UE-VCS-Pro Submit / Workspace..."),
				LOCTEXT("RCSubmitTooltip", "Open UE-VCS-Pro Submit dialog and workspace"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.StatusIcon.On")
			);
			Section.AddMenuEntryWithCommandList(
				FUEVCSProCommands::Get().SyncRepository,
				PluginCommands,
				LOCTEXT("RCSyncLabel", "UE-VCS-Pro Sync / Pull"),
				LOCTEXT("RCSyncTooltip", "Sync repository with remote"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Refresh")
			);
			Section.AddMenuEntryWithCommandList(
				FUEVCSProCommands::Get().PushRepository,
				PluginCommands,
				LOCTEXT("RCPushLabel", "UE-VCS-Pro Push"),
				LOCTEXT("RCPushTooltip", "Push commits to remote"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.CheckIn")
			);
		}
	}

	// 3. Status Bar Revision Control Menu (Bottom-Right Status Bar widget)
	{
		UToolMenu* StatusBarMenu = UToolMenus::Get()->ExtendMenu("StatusBar.ToolBar.SourceControl");
		if (StatusBarMenu)
		{
			FToolMenuSection& Section = StatusBarMenu->FindOrAddSection("UEVCSProSection", LOCTEXT("UEVCSProSectionLabel", "UE-VCS-Pro"));
			Section.AddMenuEntryWithCommandList(
				FUEVCSProCommands::Get().OpenSubmitWindow,
				PluginCommands,
				LOCTEXT("SBRCSubmitLabel", "UE-VCS-Pro Submit / Workspace..."),
				LOCTEXT("SBRCSubmitTooltip", "Open UE-VCS-Pro Submit dialog and workspace"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.StatusIcon.On")
			);
			Section.AddMenuEntryWithCommandList(
				FUEVCSProCommands::Get().SyncRepository,
				PluginCommands,
				LOCTEXT("SBRCSyncLabel", "UE-VCS-Pro Sync / Pull"),
				LOCTEXT("SBRCSyncTooltip", "Sync repository with remote"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Refresh")
			);
			Section.AddMenuEntryWithCommandList(
				FUEVCSProCommands::Get().PushRepository,
				PluginCommands,
				LOCTEXT("SBRCPushLabel", "UE-VCS-Pro Push"),
				LOCTEXT("SBRCPushTooltip", "Push commits to remote"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.CheckIn")
			);
		}
	}

	// 4. Level Editor Tools Menu
	{
		UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools");
		if (Menu)
		{
			FToolMenuSection& Section = Menu->FindOrAddSection("VCSSection", LOCTEXT("VCSSectionLabel", "Version Control"));
			Section.AddMenuEntryWithCommandList(FUEVCSProCommands::Get().OpenSubmitWindow, PluginCommands);
		}
	}

	// 5. Level Editor Window Menu
	{
		UToolMenu* WindowMenu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Window");
		if (WindowMenu)
		{
			FToolMenuSection& Section = WindowMenu->FindOrAddSection("UEVCSProWindowSection", LOCTEXT("UEVCSProWindowLabel", "Version Control"));
			Section.AddMenuEntryWithCommandList(FUEVCSProCommands::Get().OpenSubmitWindow, PluginCommands);
		}
	}

	// 6. Register Content Browser asset context menus
	FUEVCSProContentBrowserExtensions::RegisterMenus();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FUE_VCS_ProModule, UE_VCS_Pro)