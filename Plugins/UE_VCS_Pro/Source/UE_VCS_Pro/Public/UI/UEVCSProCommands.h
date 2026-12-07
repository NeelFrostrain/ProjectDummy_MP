// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"
#include "UI/UEVCSProStyle.h"

/**
 * Editor UI commands and hotkeys for UE-VCS-Pro
 */
class UE_VCS_PRO_API FUEVCSProCommands : public TCommands<FUEVCSProCommands>
{
public:
	FUEVCSProCommands()
		: TCommands<FUEVCSProCommands>(
			TEXT("UEVCSPro"),
			NSLOCTEXT("Contexts", "UEVCSPro", "UE-VCS-Pro Plugin"),
			NAME_None,
			FUEVCSProStyle::GetStyleSetName()
		)
	{
	}

#define LOCTEXT_NAMESPACE "UEVCSPro"

	virtual void RegisterCommands() override
	{
		UI_COMMAND(OpenSubmitWindow, "Submit Changes (UE-VCS-Pro)", "Open the advanced UE-VCS-Pro submit and review dialog", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control | EModifierKey::Shift, EKeys::S));
		UI_COMMAND(OpenWorkspaceTab, "Version Control Workspace", "Open or focus the docked UE-VCS-Pro version control workspace tab", EUserInterfaceActionType::Button, FInputChord());
		UI_COMMAND(SyncRepository, "Sync Repository (UE-VCS-Pro)", "Pull/Sync the latest changes from upstream remote", EUserInterfaceActionType::Button, FInputChord());
		UI_COMMAND(PushRepository, "Push Repository (UE-VCS-Pro)", "Push local commits to upstream remote", EUserInterfaceActionType::Button, FInputChord());
	}

#undef LOCTEXT_NAMESPACE

	TSharedPtr<FUICommandInfo> OpenSubmitWindow;
	TSharedPtr<FUICommandInfo> OpenWorkspaceTab;
	TSharedPtr<FUICommandInfo> SyncRepository;
	TSharedPtr<FUICommandInfo> PushRepository;
};

