// Copyright CyronicStudio. All Rights Reserved.

#include "UI/Widgets/SVcsHistoryView.h"
#include "Core/VcsMemoryLogger.h"
#include "Utils/VcsProcessHelper.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Styling/AppStyle.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "PackageTools.h"
#include "UObject/Package.h"
#include "ISourceControlModule.h"

#define LOCTEXT_NAMESPACE "SVcsHistoryView"

#include "Diff/VcsAssetDiffEngine.h"

void SVcsHistoryView::Construct(const FArguments& InArgs)
{
	OnVersionRestored = InArgs._OnVersionRestored;
	OnDiffRequested = InArgs._OnDiffRequested;

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(6.0f)
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			[
				SAssignNew(HistoryListContainer, SVerticalBox)
			]
		]
	];

	Clear();
}

void SVcsHistoryView::Clear()
{
	if (HistoryListContainer.IsValid())
	{
		HistoryListContainer->ClearChildren();
		HistoryListContainer->AddSlot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.Padding(20.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NoHistorySelected", "Select a file to view commit timeline and revisions."))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			];
	}
}

void SVcsHistoryView::SetHistory(const FString& InFilePath, const TArray<FVcsHistoryEntry>& InEntries, TSharedPtr<IVcsProvider> InProvider)
{
	CurrentFilePath = InFilePath;
	ActiveProvider = InProvider;

	if (!HistoryListContainer.IsValid()) return;
	HistoryListContainer->ClearChildren();

	if (InEntries.Num() == 0)
	{
		HistoryListContainer->AddSlot()
			.Padding(12.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NoHistoryEntries", "No previous revisions found for this file."))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			];
		return;
	}

	for (const FVcsHistoryEntry& Entry : InEntries)
	{
		HistoryListContainer->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
				.Padding(FMargin(8.0f, 6.0f))
				[
					SNew(SVerticalBox)
					// Header: Revision Pill + Author + Date + Actions
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 4.0f)
					[
						SNew(SHorizontalBox)
						// Revision Badge
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBorder)
							.BorderBackgroundColor(FLinearColor(0.2f, 0.5f, 0.9f, 1.0f))
							.Padding(FMargin(5.0f, 2.0f))
							[
								SNew(STextBlock)
								.Text(FText::FromString(Entry.ShortRevisionId.IsEmpty() ? Entry.RevisionId.Left(8) : Entry.ShortRevisionId))
								.Font(FAppStyle::GetFontStyle("SmallFontBold"))
								.ColorAndOpacity(FLinearColor::White)
							]
						]
						// Author
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(8.0f, 0.0f)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(FText::FromString(Entry.Author))
							.Font(FAppStyle::GetFontStyle("BoldFont"))
						]
						// Date
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(FText::FromString(Entry.Date != FDateTime::MinValue() ? Entry.Date.ToString(TEXT("%Y-%m-%d %H:%M")) : TEXT("")))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.Font(FAppStyle::GetFontStyle("SmallFont"))
						]
						// Diff vs Working Copy Button
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(4.0f, 0.0f)
						[
							SNew(SButton)
							.ButtonStyle(&FAppStyle::Get(), "Button")
							.Text(LOCTEXT("DiffRevBtn", "Diff vs Working Copy"))
							.ToolTipText(LOCTEXT("DiffRevTooltip", "Diff this historical revision against your current working copy"))
							.OnClicked_Lambda([this, Entry]()
							{
								DiffWithRevision(Entry);
								return FReply::Handled();
							})
						]
						// Restore Button
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SButton)
							.ButtonStyle(&FAppStyle::Get(), "Button")
							.Text(LOCTEXT("RestoreBtn", "Restore"))
							.ToolTipText(LOCTEXT("RestoreTooltip", "Restores this revision with an automatic safety backup of your current working copy."))
							.OnClicked_Lambda([this, Entry]()
							{
								RestoreVersion(Entry);
								return FReply::Handled();
							})
						]
					]
					// Commit Message Body
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2.0f, 2.0f)
					[
						SNew(STextBlock)
						.Text(FText::FromString(Entry.Message))
						.AutoWrapText(true)
					]
				]
			];
	}
}

void SVcsHistoryView::DiffWithRevision(const FVcsHistoryEntry& Entry)
{
	if (CurrentFilePath.IsEmpty()) return;

	FString Ext = FPaths::GetExtension(CurrentFilePath).ToLower();
	if (Ext == TEXT("uasset") || Ext == TEXT("umap"))
	{
		FVcsAssetDiffEngine::LaunchVisualDiffAgainstRevision(CurrentFilePath, Entry.RevisionId);
	}
	else
	{
		OnDiffRequested.ExecuteIfBound(CurrentFilePath, Entry.RevisionId);
	}
}

void SVcsHistoryView::RestoreVersion(const FVcsHistoryEntry& Entry)
{
	if (CurrentFilePath.IsEmpty() || !FPaths::FileExists(CurrentFilePath))
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("RestoreMissingTarget", "Cannot restore: target file does not exist on disk."));
		return;
	}

	if (!ActiveProvider.IsValid())
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("RestoreNoProvider", "Cannot restore: no active VCS provider."));
		return;
	}

	// 1. Check for unsaved/dirty Unreal package in Editor memory
	UPackage* LoadedPackage = nullptr;
	FString LongPackageName;
	if (FPackageName::TryConvertFilenameToLongPackageName(CurrentFilePath, LongPackageName))
	{
		LoadedPackage = FindPackage(nullptr, *LongPackageName);
		if (LoadedPackage && LoadedPackage->IsDirty())
		{
			EAppReturnType::Type DirtyConfirm = FMessageDialog::Open(
				EAppMsgType::YesNo,
				FText::FromString(FString::Printf(
					TEXT("Package '%s' has unsaved changes in Unreal Editor.\n\nRestoring revision %s will reload the package and discard unsaved in-memory changes. Continue?"),
					*LongPackageName,
					*Entry.ShortRevisionId))
			);
			if (DirtyConfirm != EAppReturnType::Yes)
			{
				return;
			}
		}
	}

	FString BackupDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UEVCSPro"), TEXT("Backups"));
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	if (!PlatformFile.DirectoryExists(*BackupDir))
	{
		PlatformFile.CreateDirectoryTree(*BackupDir);
	}

	FString TimestampStr = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	FString ShortGuid = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8);
	FString BackupFilename = FString::Printf(TEXT("%s_%s_%s"), *TimestampStr, *ShortGuid, *FPaths::GetCleanFilename(CurrentFilePath));
	FString BackupPath = FPaths::Combine(BackupDir, BackupFilename);

	EAppReturnType::Type Result = FMessageDialog::Open(
		EAppMsgType::YesNo,
		FText::FromString(FString::Printf(TEXT("Restore file to revision %s?\n\nA verified safety backup of your current file will be saved to:\n%s"), *Entry.ShortRevisionId, *BackupPath))
	);

	if (Result != EAppReturnType::Yes) return;

	// 2. Create and verify safety backup copy BEFORE exporting or modifying target
	const int64 OriginalSize = IFileManager::Get().FileSize(*CurrentFilePath);
	const uint32 CopyResult = IFileManager::Get().Copy(*BackupPath, *CurrentFilePath);
	const int64 BackupSize = IFileManager::Get().FileSize(*BackupPath);
	if (CopyResult != COPY_OK || !FPaths::FileExists(BackupPath) || BackupSize != OriginalSize)
	{
		FMessageDialog::Open(
			EAppMsgType::Ok,
			FText::FromString(FString::Printf(TEXT("Restore aborted: failed to create verified safety backup at:\n%s\n\nYour working file was not modified."), *BackupPath))
		);
		return;
	}

	// 3. Export revision to a unique temporary file (never directly to CurrentFilePath)
	const FString TempExt = FPaths::GetExtension(CurrentFilePath, true);
	const FString UniqueTempExportPath = FVcsProcessHelper::CreateUniqueTempFilePath(TEXT("RestoreExport"), TempExt.IsEmpty() ? TEXT(".tmp") : TempExt);

	FString ExportError;
	const bool bExported = ActiveProvider->DumpRevisionToFile(CurrentFilePath, Entry.RevisionId, UniqueTempExportPath, ExportError);
	if (!bExported || !FPaths::FileExists(UniqueTempExportPath))
	{
		IFileManager::Get().Delete(*UniqueTempExportPath, false, true);
		FMessageDialog::Open(
			EAppMsgType::Ok,
			FText::FromString(FString::Printf(
				TEXT("Restore failed while exporting revision %s:\n%s\n\nYour working file was NOT modified. Safety backup is at:\n%s"),
				*Entry.ShortRevisionId,
				*(ExportError.IsEmpty() ? TEXT("Unknown export error.") : ExportError),
				*BackupPath))
		);
		return;
	}

	// 4. Validate exported result (Unreal packages must be non-empty)
	const int64 ExportedSize = IFileManager::Get().FileSize(*UniqueTempExportPath);
	const FString ExtLower = FPaths::GetExtension(CurrentFilePath).ToLower();
	if ((ExtLower == TEXT("uasset") || ExtLower == TEXT("umap")) && ExportedSize <= 0)
	{
		IFileManager::Get().Delete(*UniqueTempExportPath, false, true);
		FMessageDialog::Open(
			EAppMsgType::Ok,
			FText::FromString(FString::Printf(
				TEXT("Restore failed: exported Unreal package for revision %s is empty or invalid.\n\nYour working file was NOT modified."),
				*Entry.ShortRevisionId))
		);
		return;
	}

	// 5. Replace working file only after backup + export + validation succeed
	if (IFileManager::Get().IsReadOnly(*CurrentFilePath))
	{
		PlatformFile.SetReadOnly(*CurrentFilePath, false);
	}

	if (!IFileManager::Get().Move(*CurrentFilePath, *UniqueTempExportPath, true, true))
	{
		IFileManager::Get().Delete(*UniqueTempExportPath, false, true);
		FMessageDialog::Open(
			EAppMsgType::Ok,
			FText::FromString(FString::Printf(
				TEXT("Restore failed while replacing working file:\n%s\n\nSafety backup is preserved at:\n%s"),
				*CurrentFilePath,
				*BackupPath))
		);
		return;
	}

	// 6. Reload Unreal package in Editor memory if loaded
	if (LoadedPackage)
	{
		TArray<UPackage*> PackagesToReload;
		PackagesToReload.Add(LoadedPackage);
		FText ReloadError;
		UPackageTools::ReloadPackages(PackagesToReload, ReloadError, EReloadPackagesInteractionMode::AssumePositive);
	}

	if (ISourceControlModule::Get().IsEnabled())
	{
		TArray<FString> UpdatedFiles;
		UpdatedFiles.Add(CurrentFilePath);
		ISourceControlModule::Get().QueueStatusUpdate(UpdatedFiles);
	}

	// 7. Log restoration in memory.md
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = ActiveProvider->GetProviderName().ToString();
	LogEntry.Action = TEXT("Version Restored");
	LogEntry.Files.Add(FPaths::GetCleanFilename(CurrentFilePath));
	LogEntry.Description = FString::Printf(TEXT("Restored version %s (Safety backup: %s)"), *Entry.ShortRevisionId, *BackupFilename);
	LogEntry.Result = TEXT("Success");
	FVcsMemoryLogger::Get().LogSession(LogEntry);

	FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Version %s restored successfully.\nBackup saved to:\n%s"), *Entry.ShortRevisionId, *BackupPath)));
	OnVersionRestored.ExecuteIfBound();
}

#undef LOCTEXT_NAMESPACE
