// Copyright CyronicStudio. All Rights Reserved.

#include "UI/UEVCSProContentBrowserExtensions.h"
#include "UI/SVcsSubmitDialog.h"
#include "Diff/VcsAssetDiffEngine.h"
#include "Core/VcsProviderRegistry.h"
#include "ToolMenus.h"
#include "ContentBrowserMenuContexts.h"
#include "Styling/AppStyle.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"

#define LOCTEXT_NAMESPACE "UEVCSProContentBrowserExtensions"

static void ExecuteSubmitAsset(const FToolMenuContext& InContext)
{
	SVcsSubmitDialog::OpenDialog();
}

static void ExecuteVisualDiff(const FToolMenuContext& InContext)
{
	const UContentBrowserAssetContextMenuContext* Context = InContext.FindContext<UContentBrowserAssetContextMenuContext>();
	if (Context)
	{
		for (const FAssetData& AssetData : Context->SelectedAssets)
		{
			FString PackageFilename;
			if (FPackageName::TryConvertLongPackageNameToFilename(AssetData.PackageName.ToString(), PackageFilename, FPackageName::GetAssetPackageExtension()))
			{
				FVcsAssetDiffEngine::LaunchVisualDiff(PackageFilename);
			}
			else
			{
				FVcsAssetDiffEngine::LaunchVisualDiff(AssetData.PackageName.ToString());
			}
			break;
		}
	}
}

static void ExecuteLockAsset(const FToolMenuContext& InContext)
{
	TSharedPtr<IVcsProvider> Provider = FVcsProviderRegistry::Get().GetActiveProvider();
	if (!Provider.IsValid()) return;

	const UContentBrowserAssetContextMenuContext* Context = InContext.FindContext<UContentBrowserAssetContextMenuContext>();
	if (Context)
	{
		TArray<FString> Files;
		for (const FAssetData& AssetData : Context->SelectedAssets)
		{
			FString PackageFilename;
			if (FPackageName::TryConvertLongPackageNameToFilename(AssetData.PackageName.ToString(), PackageFilename, FPackageName::GetAssetPackageExtension()))
			{
				Files.Add(PackageFilename);
			}
			else
			{
				Files.Add(AssetData.PackageName.ToString());
			}
		}
		FString Error;
		if (Provider->Lock(Files, Error))
		{
			FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("LockSuccess", "Asset locked successfully."));
		}
		else
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Lock failed: %s"), *Error)));
		}
	}
}

static void ExecuteUnlockAsset(const FToolMenuContext& InContext)
{
	TSharedPtr<IVcsProvider> Provider = FVcsProviderRegistry::Get().GetActiveProvider();
	if (!Provider.IsValid()) return;

	const UContentBrowserAssetContextMenuContext* Context = InContext.FindContext<UContentBrowserAssetContextMenuContext>();
	if (Context)
	{
		TArray<FString> Files;
		for (const FAssetData& AssetData : Context->SelectedAssets)
		{
			FString PackageFilename;
			if (FPackageName::TryConvertLongPackageNameToFilename(AssetData.PackageName.ToString(), PackageFilename, FPackageName::GetAssetPackageExtension()))
			{
				Files.Add(PackageFilename);
			}
			else
			{
				Files.Add(AssetData.PackageName.ToString());
			}
		}
		FString Error;
		if (Provider->Unlock(Files, Error))
		{
			FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("UnlockSuccess", "Asset unlocked successfully."));
		}
		else
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Unlock failed: %s"), *Error)));
		}
	}
}

void FUEVCSProContentBrowserExtensions::RegisterMenus()
{
	UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("ContentBrowser.AssetContextMenu");
	if (!Menu) return;

	FToolMenuSection& Section = Menu->FindOrAddSection("UEVCSProAssetActions", LOCTEXT("UEVCSProAssetActionsLabel", "Version Control (UE-VCS-Pro)"));

	Section.AddMenuEntry(
		"SubmitAsset",
		LOCTEXT("SubmitAssetLabel", "Submit Asset(s)..."),
		LOCTEXT("SubmitAssetTooltip", "Open the submit dialog to review and submit selected assets"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Submit"),
		FToolMenuExecuteAction::CreateStatic(&ExecuteSubmitAsset)
	);

	Section.AddMenuEntry(
		"VisualDiffAsset",
		LOCTEXT("VisualDiffAssetLabel", "Visual Diff against HEAD"),
		LOCTEXT("VisualDiffAssetTooltip", "Open Unreal's visual diff tool for this asset"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Diff"),
		FToolMenuExecuteAction::CreateStatic(&ExecuteVisualDiff)
	);

	Section.AddMenuEntry(
		"LockAsset",
		LOCTEXT("LockAssetLabel", "Lock Asset"),
		LOCTEXT("LockAssetTooltip", "Acquire exclusive lock on selected asset in VCS"),
		FSlateIcon(),
		FToolMenuExecuteAction::CreateStatic(&ExecuteLockAsset)
	);

	Section.AddMenuEntry(
		"UnlockAsset",
		LOCTEXT("UnlockAssetLabel", "Unlock Asset"),
		LOCTEXT("UnlockAssetTooltip", "Release lock on selected asset"),
		FSlateIcon(),
		FToolMenuExecuteAction::CreateStatic(&ExecuteUnlockAsset)
	);
}

#undef LOCTEXT_NAMESPACE
