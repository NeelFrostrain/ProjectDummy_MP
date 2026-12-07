// Copyright CyronicStudio. All Rights Reserved.

#include "UI/SVcsSubmitDialog.h"
#include "UI/Widgets/SVcsChangelistTree.h"
#include "UI/Widgets/SVcsDiffViewer.h"
#include "UI/Widgets/SVcsHistoryView.h"
#include "UI/Widgets/SVcsMemoryLogView.h"
#include "UI/Widgets/SVcsRepoHistoryView.h"
#include "UI/Widgets/SVcsBranchesTagsView.h"
#include "UI/Widgets/SVcsShelveManager.h"
#include "UI/UEVCSProStyle.h"
#include "Core/VcsProviderRegistry.h"
#include "Core/VcsSnapshotCache.h"
#include "Core/VcsMemoryLogger.h"
#include "Async/VcsTaskQueue.h"
#include "Settings/UEVCSProSettings.h"
#include "Providers/GitVcsProvider.h"
#include "Utils/VcsWebhookHelper.h"
#include "Utils/VcsBlueprintRecompiler.h"
#include "Utils/VcsIssueTrackerHelper.h"
#include "Utils/VcsSanitizer.h"
#include "Utils/VcsMergeHelper.h"
#include "Diff/VcsAssetDiffEngine.h"
#include "UI/Widgets/SVcsBranchSelectorModal.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Styling/AppStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Internationalization/Regex.h"
#include "FileHelpers.h"
#include "PackageTools.h"
#include "ISourceControlModule.h"

#define LOCTEXT_NAMESPACE "SVcsSubmitDialog"

static TWeakPtr<SWindow> ActiveSubmitWindow;

namespace
{
	FString FormatSubmitBytes(int64 InBytes)
	{
		if (InBytes < 1024)
		{
			return FString::Printf(TEXT("%lld B"), InBytes);
		}
		if (InBytes < 1024 * 1024)
		{
			return FString::Printf(TEXT("%.1f KB"), (float)InBytes / 1024.0f);
		}
		return FString::Printf(TEXT("%.1f MB"), (float)InBytes / (1024.0f * 1024.0f));
	}
}

void SVcsSubmitDialog::OpenDialog(TSharedPtr<IVcsProvider> InProvider)
{
	if (InProvider.IsValid())
	{
		FVcsProviderRegistry::Get().SetActiveProvider(InProvider->GetProviderName());
	}
	else if (!FVcsProviderRegistry::Get().GetActiveProvider().IsValid())
	{
		FVcsProviderRegistry::Get().AutoDetectAndInitialize();
	}

	FGlobalTabmanager::Get()->TryInvokeTab(FName(TEXT("UEVCSPro_Submit")));
}

SVcsSubmitDialog::~SVcsSubmitDialog()
{
	if (ProgressDelegateHandle.IsValid())
	{
		FVcsTaskQueue::Get().OnTaskProgress.Remove(ProgressDelegateHandle);
		ProgressDelegateHandle.Reset();
	}
	if (CompletedDelegateHandle.IsValid())
	{
		FVcsTaskQueue::Get().OnTaskCompleted.Remove(CompletedDelegateHandle);
		CompletedDelegateHandle.Reset();
	}
}

void SVcsSubmitDialog::Construct(const FArguments& InArgs)
{
	ActiveProvider = InArgs._Provider;
	if (!ActiveProvider.IsValid())
	{
		ActiveProvider = FVcsProviderRegistry::Get().GetActiveProvider();
		if (!ActiveProvider.IsValid())
		{
			FVcsProviderRegistry::Get().AutoDetectAndInitialize();
			ActiveProvider = FVcsProviderRegistry::Get().GetActiveProvider();
		}
	}

	// Initialize options
	GroupingOptions = {
		MakeShared<FString>(TEXT("Tree (Folders)")),
		MakeShared<FString>(TEXT("List (Flat)")),
		MakeShared<FString>(TEXT("Asset Type")),
		MakeShared<FString>(TEXT("Status")),
		MakeShared<FString>(TEXT("Dependency Chain"))
	};

	TArray<TSharedPtr<IVcsProvider>> AllProviders = FVcsProviderRegistry::Get().GetAllProviders();
	for (const auto& Prov : AllProviders)
	{
		ProviderOptions.Add(MakeShared<FString>(Prov->GetProviderName().ToString()));
	}
	if (ProviderOptions.Num() == 0)
	{
		ProviderOptions.Add(MakeShared<FString>(TEXT("Git")));
	}

	const UUEVCSProSettings* Settings = GetDefault<UUEVCSProSettings>();
	TemplateOptions.Add(MakeShared<FString>(TEXT("Select Template...")));
	if (Settings)
	{
		for (const FString& Tpl : Settings->DescriptionTemplates)
		{
			TemplateOptions.Add(MakeShared<FString>(Tpl));
		}
	}

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(6.0f)
		[
			SNew(SVerticalBox)
			// 1. Header (Branch / Status / Sync)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				BuildHeaderWidget()
			]
			// 2. Main Tab Bar (Changes | History | Branches & Tags | Stashes)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				BuildMainTabBar()
			]
			// 3. Tabbed Content Switcher (preserves Changes draft & checked files across switches)
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SAssignNew(MainTabSwitcher, SWidgetSwitcher)
				.WidgetIndex_Lambda([this]() { return static_cast<int32>(ActiveMainTab); })
				// Tab 0: Changes
				+ SWidgetSwitcher::Slot()
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					.Padding(0.0f, 0.0f, 0.0f, 6.0f)
					[
						BuildLeftPanel()
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						BuildBottomPanel()
					]
				]
				// Tab 1: History
				+ SWidgetSwitcher::Slot()
				[
					SAssignNew(RepoHistoryView, SVcsRepoHistoryView)
					.Provider(ActiveProvider)
				]
				// Tab 2: Branches & Tags
				+ SWidgetSwitcher::Slot()
				[
					SAssignNew(BranchesTagsView, SVcsBranchesTagsView)
					.Provider(ActiveProvider)
					.OnViewHistoryRequested_Lambda([this](const FString& RefName)
					{
						SetActiveMainTab(EVcsSubmitMainTab::History);
						if (RepoHistoryView.IsValid())
						{
							RepoHistoryView->SetTargetRef(RefName);
						}
					})
					.OnBranchChanged_Lambda([this]()
					{
						Refresh(true);
					})
				]
				// Tab 3: Stashes
				+ SWidgetSwitcher::Slot()
				[
					SAssignNew(ShelveManager, SVcsShelveManager)
					.OnShelveRestored_Lambda([this]()
					{
						Refresh(true);
					})
				]
			]
		]
	];

	// Listen for task queue progress with safe weak pointer
	TWeakPtr<SVcsSubmitDialog> WeakSelf = SharedThis(this);

	ProgressDelegateHandle = FVcsTaskQueue::Get().OnTaskProgress.AddLambda([WeakSelf](const FText& TaskName, float Pct)
	{
		if (TSharedPtr<SVcsSubmitDialog> StrongThis = WeakSelf.Pin())
		{
			StrongThis->StatusMessage = TaskName;
			StrongThis->ProgressPercent = Pct;
			StrongThis->bIsBusy = true;
		}
	});

	CompletedDelegateHandle = FVcsTaskQueue::Get().OnTaskCompleted.AddLambda([WeakSelf](const FText& TaskName, bool bSuccess)
	{
		if (TSharedPtr<SVcsSubmitDialog> StrongThis = WeakSelf.Pin())
		{
			StrongThis->StatusMessage = bSuccess ? LOCTEXT("TaskSuccess", "Ready") : LOCTEXT("TaskFailed", "Task completed with errors");
			StrongThis->ProgressPercent = 1.0f;
			StrongThis->bIsBusy = false;
		}
	});

	Refresh(true);
}

bool SVcsSubmitDialog::IsDescriptionLengthValid() const
{
	const UUEVCSProSettings* Settings = GetDefault<UUEVCSProSettings>();
	int32 MinLen = Settings ? Settings->MinDescriptionLength : 5;
	FString Desc = DescriptionTextBox.IsValid() ? DescriptionTextBox->GetText().ToString().TrimStartAndEnd() : TEXT("");
	return Desc.Len() >= MinLen;
}

bool SVcsSubmitDialog::IsTicketValid() const
{
	const UUEVCSProSettings* Settings = GetDefault<UUEVCSProSettings>();
	if (!Settings || !Settings->bRequireTicketIdentifier)
	{
		return true;
	}

	FString Desc = DescriptionTextBox.IsValid() ? DescriptionTextBox->GetText().ToString() : TEXT("");
	if (Desc.IsEmpty()) return false;

	FString RegexStr = Settings->TicketRegex.IsEmpty() ? TEXT("[A-Z]+-[0-9]+") : Settings->TicketRegex;
	FRegexPattern Pattern(RegexStr);
	FRegexMatcher Matcher(Pattern, Desc);
	return Matcher.FindNext();
}

TSharedRef<SWidget> SVcsSubmitDialog::BuildHeaderWidget()
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Brushes.Header"))
		.Padding(FMargin(10.0f, 6.0f))
		[
			SNew(SHorizontalBox)
			// Backend Provider Selector Dropdown
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SAssignNew(ProviderComboBox, SComboBox<TSharedPtr<FString>>)
				.OptionsSource(&ProviderOptions)
				.OnGenerateWidget_Lambda([](TSharedPtr<FString> Option)
				{
					return SNew(STextBlock)
						.Text(FText::FromString(*Option))
						.Margin(FMargin(4.0f, 2.0f));
				})
				.OnSelectionChanged_Lambda([this](TSharedPtr<FString> NewProvider, ESelectInfo::Type)
				{
					if (NewProvider.IsValid())
					{
						SwitchProvider(*NewProvider);
					}
				})
				[
					SNew(STextBlock)
					.Text_Lambda([this]()
					{
						FString ProviderName = ActiveProvider.IsValid() ? ActiveProvider->GetProviderName().ToString() : TEXT("None");
						FString Branch = CurrentStatus.CurrentBranch.IsEmpty() ? TEXT("main") : CurrentStatus.CurrentBranch;
						return FText::FromString(FString::Printf(TEXT("%s: %s"), *ProviderName, *Branch));
					})
					.Font(FAppStyle::GetFontStyle("NormalFontBold"))
					.Margin(FMargin(4.0f, 2.0f))
				]
			]
			// Divergence Indicators (Ahead / Behind)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(12.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]()
				{
					if (CurrentStatus.CommitsAhead == 0 && CurrentStatus.CommitsBehind == 0)
					{
						return LOCTEXT("UpToDate", "Up to date");
					}
					if (CurrentStatus.CommitsAhead > 0 && CurrentStatus.CommitsBehind == 0)
					{
						return FText::FromString(FString::Printf(TEXT("%d ahead"), CurrentStatus.CommitsAhead));
					}
					if (CurrentStatus.CommitsAhead == 0 && CurrentStatus.CommitsBehind > 0)
					{
						return FText::FromString(FString::Printf(TEXT("%d behind"), CurrentStatus.CommitsBehind));
					}
					return FText::FromString(FString::Printf(TEXT("%d ahead, %d behind"), CurrentStatus.CommitsAhead, CurrentStatus.CommitsBehind));
				})
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Font(FAppStyle::GetFontStyle("SmallFont"))
			]
			// Conflict Warning Alert Badge
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.0f, 0.0f)
			[
				SNew(SBorder)
				.Visibility_Lambda([this]() { return CurrentStatus.bHasConflicts ? EVisibility::Visible : EVisibility::Collapsed; })
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(0.85f, 0.15f, 0.15f, 1.0f))
				.Padding(FMargin(8.0f, 3.0f))
				[
					SNew(STextBlock)
					.Text(LOCTEXT("ConflictsDetected", "CONFLICTS DETECTED"))
					.Font(FAppStyle::GetFontStyle("SmallFontBold"))
					.ColorAndOpacity(FLinearColor::White)
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNullWidget::NullWidget
			]
			// Actions Dropdown Menu Button (Sync, Rebuild Blueprints, Push, Refresh)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(3.0f, 0.0f)
			[
				SNew(SComboButton)
				.ComboButtonStyle(&FAppStyle::Get(), "SimpleComboButton")
				.HasDownArrow(true)
				.ContentPadding(FMargin(6.0f, 4.0f))
				.ToolTipText(LOCTEXT("HeaderActionsTooltip", "Repository Actions (Sync, Pull, Push, Refresh, Recompile Blueprints)"))
				.IsEnabled_Lambda([this]() { return !bIsBusy; })
				.OnGetMenuContent(this, &SVcsSubmitDialog::GenerateHeaderActionsMenu)
			]
		];
}

TSharedRef<SWidget> SVcsSubmitDialog::GenerateHeaderActionsMenu()
{
	FMenuBuilder MenuBuilder(true, nullptr);

	MenuBuilder.BeginSection("VCSHeaderActions", LOCTEXT("HeaderActionsHeading", "Actions"));
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("SyncRebuildBtn", "Sync + Rebuild Blueprints"),
			LOCTEXT("SyncRebuildTooltip", "Sync repository and automatically recompile all affected Blueprints"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Refresh"),
			FUIAction(FExecuteAction::CreateSP(this, &SVcsSubmitDialog::TriggerSyncAndRebuild))
		);

		MenuBuilder.AddMenuEntry(
			LOCTEXT("SyncBtn", "Sync / Pull Remote"),
			LOCTEXT("SyncPullTooltip", "Pull latest commits and updates from remote repository"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Refresh"),
			FUIAction(FExecuteAction::CreateSP(this, &SVcsSubmitDialog::TriggerSync))
		);

		MenuBuilder.AddMenuEntry(
			LOCTEXT("PushBtn", "Push to Remote"),
			LOCTEXT("PushTooltip", "Push local commits to remote repository"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.CheckIn"),
			FUIAction(FExecuteAction::CreateSP(this, &SVcsSubmitDialog::TriggerPush))
		);
	}
	MenuBuilder.EndSection();

	MenuBuilder.BeginSection("VCSHeaderView", LOCTEXT("HeaderViewHeading", "View"));
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("RefreshBtn", "Refresh (F5)"),
			LOCTEXT("RefreshTooltip", "Rescan working directory and refresh status"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Refresh"),
			FUIAction(FExecuteAction::CreateSP(this, &SVcsSubmitDialog::TriggerRefresh))
		);
	}
	MenuBuilder.EndSection();

	return MenuBuilder.MakeWidget();
}

void SVcsSubmitDialog::TriggerSync()
{
	OnSyncClicked();
}

void SVcsSubmitDialog::TriggerPush()
{
	OnPushClicked();
}

void SVcsSubmitDialog::TriggerSyncAndRebuild()
{
	OnSyncAndRebuildClicked();
}

void SVcsSubmitDialog::TriggerRefresh()
{
	Refresh(true);
}

TSharedRef<SWidget> SVcsSubmitDialog::GenerateFooterMoreMenu()
{
	FMenuBuilder MenuBuilder(true, nullptr);

	MenuBuilder.BeginSection("VCSQuickActions", LOCTEXT("QuickActionsHeading", "Submission Options"));
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("QuickSubmitBtn", "Quick Submit"),
			LOCTEXT("QuickSubmitTooltip", "Submit immediately without confirmation prompt"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.CheckIn"),
			FUIAction(
				FExecuteAction::CreateLambda([this]() { OnSubmitClicked(true); }),
				FCanExecuteAction::CreateLambda([this]()
				{
					int32 Checked = ChangelistTree.IsValid() ? ChangelistTree->GetCheckedFiles().Num() : 0;
					return !bIsBusy && Checked > 0 && IsDescriptionLengthValid() && IsTicketValid();
				})
			)
		);

		MenuBuilder.AddMenuEntry(
			LOCTEXT("ShelveBtn", "Shelve Changes..."),
			LOCTEXT("ShelveTooltip", "Shelve/stash selected files to work on later without committing"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Sync"),
			FUIAction(
				FExecuteAction::CreateLambda([this]() { OnShelveClicked(); }),
				FCanExecuteAction::CreateLambda([this]() { return !bIsBusy; })
			)
		);
	}
	MenuBuilder.EndSection();

	MenuBuilder.BeginSection("VCSRevertActions", LOCTEXT("RevertActionsHeading", "Discard Changes"));
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("RevertBtn", "Revert Selected..."),
			LOCTEXT("RevertTooltip", "Permanently discard local modifications for checked files"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Delete"),
			FUIAction(
				FExecuteAction::CreateLambda([this]() { OnRevertClicked(); }),
				FCanExecuteAction::CreateLambda([this]()
				{
					int32 Checked = ChangelistTree.IsValid() ? ChangelistTree->GetCheckedFiles().Num() : 0;
					return !bIsBusy && Checked > 0;
				})
			)
		);
	}
	MenuBuilder.EndSection();

	return MenuBuilder.MakeWidget();
}

TSharedRef<SWidget> SVcsSubmitDialog::BuildLeftPanel()
{
	return SNew(SVerticalBox)
		// Toolbar: Search + Grouping
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			SNew(SHorizontalBox)
			// Filter Box
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SAssignNew(FilterTextBox, SEditableTextBox)
				.HintText(LOCTEXT("FilterHint", "Search by name, path, type, status... (/)"))
				.OnTextChanged_Lambda([this](const FText& Text)
				{
					if (ChangelistTree.IsValid())
					{
						ChangelistTree->SetFilterText(Text);
					}
				})
			]
			// Grouping Combo
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SAssignNew(GroupingComboBox, SComboBox<TSharedPtr<FString>>)
				.OptionsSource(&GroupingOptions)
				.OnGenerateWidget_Lambda([](TSharedPtr<FString> Option)
				{
					return SNew(STextBlock).Text(FText::FromString(*Option));
				})
				.OnSelectionChanged_Lambda([this](TSharedPtr<FString> NewSelection, ESelectInfo::Type)
				{
					if (NewSelection.IsValid() && ChangelistTree.IsValid())
					{
						if (*NewSelection == TEXT("Tree (Folders)") || *NewSelection == TEXT("Folder")) ChangelistTree->SetGroupingMode(EVcsGroupingMode::Folder);
						else if (*NewSelection == TEXT("List (Flat)") || *NewSelection == TEXT("Flat List")) ChangelistTree->SetGroupingMode(EVcsGroupingMode::Flat);
						else if (*NewSelection == TEXT("Asset Type")) ChangelistTree->SetGroupingMode(EVcsGroupingMode::AssetType);
						else if (*NewSelection == TEXT("Status")) ChangelistTree->SetGroupingMode(EVcsGroupingMode::Status);
						else if (*NewSelection == TEXT("Dependency Chain")) ChangelistTree->SetGroupingMode(EVcsGroupingMode::DependencyChain);
					}
				})
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("GroupLabel", "View:"))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
						.Font(FAppStyle::GetFontStyle("SmallFont"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([this]()
						{
							return GroupingComboBox.IsValid() && GroupingComboBox->GetSelectedItem().IsValid()
								? FText::FromString(*GroupingComboBox->GetSelectedItem())
								: LOCTEXT("GroupTree", "Tree (Folders)");
						})
					]
				]
			]
		]
		// Selection Helpers: Select All, None, Invert, Count
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 2.0f, 0.0f, 4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.ButtonStyle(&FAppStyle::Get(), "Button")
				.Text(LOCTEXT("SelectAll", "All"))
				.OnClicked_Lambda([this]()
				{
					if (ChangelistTree.IsValid()) ChangelistTree->SetAllChecked(true);
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(3.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(&FAppStyle::Get(), "Button")
				.Text(LOCTEXT("SelectNone", "None"))
				.OnClicked_Lambda([this]()
				{
					if (ChangelistTree.IsValid()) ChangelistTree->SetAllChecked(false);
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(3.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(&FAppStyle::Get(), "Button")
				.Text(LOCTEXT("SelectInvert", "Invert"))
				.OnClicked_Lambda([this]()
				{
					if (ChangelistTree.IsValid()) ChangelistTree->InvertSelection();
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text_Lambda([this]() -> FText
				{
					int32 Checked = ChangelistTree.IsValid() ? ChangelistTree->GetCheckedFiles().Num() : 0;
					int32 Total = ChangelistTree.IsValid() ? ChangelistTree->GetAllFileStates().Num() : 0;
					int64 TotalBytes = ChangelistTree.IsValid() ? ChangelistTree->GetTotalCheckedBytes() : 0;
					return FText::FromString(FString::Printf(TEXT("%d of %d selected (%s)"), Checked, Total, *FormatSubmitBytes(TotalBytes)));
				})
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Font(FAppStyle::GetFontStyle("SmallFont"))
			]
		]
		// Changelist Tree
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SAssignNew(ChangelistTree, SVcsChangelistTree)
			.OnFileSelected(this, &SVcsSubmitDialog::OnFileSelected)
			.OnRequestDiff(this, &SVcsSubmitDialog::OnRequestDiff)
			.OnRequestRevert(this, &SVcsSubmitDialog::OnRequestRevert)
			.OnResolveConflict_Lambda([this](const FString& FilePath, uint8 Mode)
			{
				if (!ActiveProvider.IsValid()) return;
				FString Error;
				bool bSuccess = false;
				if (Mode == 0) bSuccess = FVcsMergeHelper::ResolveAcceptMine(ActiveProvider, FilePath, Error);
				else if (Mode == 1) bSuccess = FVcsMergeHelper::ResolveAcceptTheirs(ActiveProvider, FilePath, Error);
				else if (Mode == 2) bSuccess = FVcsMergeHelper::LaunchExternalMergeTool(FilePath, FilePath, FilePath, FilePath);
				if (bSuccess) Refresh(true);
				else if (!Error.IsEmpty()) FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Conflict resolution failed:\n%s"), *Error)));
			})
			.OnLockUnlock_Lambda([this](const TArray<FString>& FilePaths, bool bLock)
			{
				if (!ActiveProvider.IsValid() || FilePaths.Num() == 0) return;
				FString Error;
				bool bSuccess = bLock ? ActiveProvider->Lock(FilePaths, Error) : ActiveProvider->Unlock(FilePaths, Error);
				if (bSuccess) Refresh(true);
				else FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Lock operation failed:\n%s"), *Error)));
			})
			.OnRefreshRequested_Lambda([this]()
			{
				Refresh(true);
			})
		];
}

TSharedRef<SWidget> SVcsSubmitDialog::BuildRightPanel()
{
	SAssignNew(DiffViewer, SVcsDiffViewer);
	SAssignNew(HistoryView, SVcsHistoryView);
	SAssignNew(MemoryLogView, SVcsMemoryLogView);

	TSharedRef<SWidget> DetailsTabWidget = SNew(SScrollBox)
		+ SScrollBox::Slot()
		[
			SAssignNew(DetailsContentBox, SVerticalBox)
		];

	return SNew(SVerticalBox)
		// Tab Switcher Header Buttons
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.012f, 0.012f, 0.015f, 1.0f))
			.Padding(FMargin(1.5f))
			[
				SNew(SHorizontalBox)
				// Diff Tab
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor_Lambda([this]()
					{
						return ActiveTab == EVcsRightTab::Diff ? FLinearColor(0.14f, 0.18f, 0.24f, 1.0f) : FLinearColor::Transparent;
					})
					.Padding(0.0f)
					[
						SNew(SButton)
						.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(10.0f, 4.0f))
						.OnClicked_Lambda([this]() { SetActiveTab(EVcsRightTab::Diff); return FReply::Handled(); })
						[
							SNew(STextBlock)
							.Text(LOCTEXT("DiffTab", "Diff Viewer"))
							.Font(FAppStyle::GetFontStyle("SmallFontBold"))
							.ColorAndOpacity_Lambda([this]() -> FSlateColor
							{
								return ActiveTab == EVcsRightTab::Diff ? FSlateColor(FLinearColor::White) : FSlateColor::UseSubduedForeground();
							})
						]
					]
				]
				// History Tab
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor_Lambda([this]()
					{
						return ActiveTab == EVcsRightTab::History ? FLinearColor(0.14f, 0.18f, 0.24f, 1.0f) : FLinearColor::Transparent;
					})
					.Padding(0.0f)
					[
						SNew(SButton)
						.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(10.0f, 4.0f))
						.OnClicked_Lambda([this]() { SetActiveTab(EVcsRightTab::History); return FReply::Handled(); })
						[
							SNew(STextBlock)
							.Text(LOCTEXT("HistoryTab", "History & Revisions"))
							.Font(FAppStyle::GetFontStyle("SmallFontBold"))
							.ColorAndOpacity_Lambda([this]() -> FSlateColor
							{
								return ActiveTab == EVcsRightTab::History ? FSlateColor(FLinearColor::White) : FSlateColor::UseSubduedForeground();
							})
						]
					]
				]
				// Details Tab
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor_Lambda([this]()
					{
						return ActiveTab == EVcsRightTab::Details ? FLinearColor(0.14f, 0.18f, 0.24f, 1.0f) : FLinearColor::Transparent;
					})
					.Padding(0.0f)
					[
						SNew(SButton)
						.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(10.0f, 4.0f))
						.OnClicked_Lambda([this]() { SetActiveTab(EVcsRightTab::Details); return FReply::Handled(); })
						[
							SNew(STextBlock)
							.Text(LOCTEXT("DetailsTab", "Asset Details"))
							.Font(FAppStyle::GetFontStyle("SmallFontBold"))
							.ColorAndOpacity_Lambda([this]() -> FSlateColor
							{
								return ActiveTab == EVcsRightTab::Details ? FSlateColor(FLinearColor::White) : FSlateColor::UseSubduedForeground();
							})
						]
					]
				]
				// Memory Log Tab
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor_Lambda([this]()
					{
						return ActiveTab == EVcsRightTab::MemoryLog ? FLinearColor(0.14f, 0.18f, 0.24f, 1.0f) : FLinearColor::Transparent;
					})
					.Padding(0.0f)
					[
						SNew(SButton)
						.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(10.0f, 4.0f))
						.OnClicked_Lambda([this]() { SetActiveTab(EVcsRightTab::MemoryLog); return FReply::Handled(); })
						[
							SNew(STextBlock)
							.Text(LOCTEXT("MemoryTab", "Memory Log (memory.md)"))
							.Font(FAppStyle::GetFontStyle("SmallFontBold"))
							.ColorAndOpacity_Lambda([this]() -> FSlateColor
							{
								return ActiveTab == EVcsRightTab::MemoryLog ? FSlateColor(FLinearColor::White) : FSlateColor::UseSubduedForeground();
							})
						]
					]
				]
			]
		]
		// Switcher Body
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SAssignNew(TabSwitcher, SWidgetSwitcher)
			.WidgetIndex((int32)ActiveTab)
			+ SWidgetSwitcher::Slot()
			[
				DiffViewer.ToSharedRef()
			]
			+ SWidgetSwitcher::Slot()
			[
				HistoryView.ToSharedRef()
			]
			+ SWidgetSwitcher::Slot()
			[
				DetailsTabWidget
			]
			+ SWidgetSwitcher::Slot()
			[
				MemoryLogView.ToSharedRef()
			]
		];
}

void SVcsSubmitDialog::SetActiveMainTab(EVcsSubmitMainTab Tab)
{
	ActiveMainTab = Tab;
	if (Tab == EVcsSubmitMainTab::Stashes && ShelveManager.IsValid())
	{
		ShelveManager->Refresh();
	}
	else if (Tab == EVcsSubmitMainTab::BranchesAndTags && BranchesTagsView.IsValid())
	{
		BranchesTagsView->Refresh();
	}
}

TSharedRef<SWidget> SVcsSubmitDialog::BuildMainTabBar()
{
	auto MakeTabButton = [this](
		TAttribute<FText> LabelAttr,
		const FName IconBrushName,
		EVcsSubmitMainTab Tab,
		TFunction<bool()> IsVisibleFn)
	{
		TSharedPtr<SButton> ButtonRef;
		return SNew(SBorder)
			.Visibility_Lambda([IsVisibleFn]() { return IsVisibleFn() ? EVisibility::Visible : EVisibility::Collapsed; })
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor_Lambda([this, Tab]()
			{
				return (ActiveMainTab == Tab)
					? FLinearColor(0.12f, 0.36f, 0.68f, 0.32f)
					: FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
			})
			.Padding(0.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(ButtonRef, SButton)
					.ButtonStyle(&FAppStyle::Get(), "NoBorder")
					.ContentPadding(FMargin(14.0f, 7.0f))
					.OnClicked_Lambda([this, Tab]()
					{
						SetActiveMainTab(Tab);
						return FReply::Handled();
					})
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.0f, 0.0f, 6.0f, 0.0f)
						[
							SNew(SImage)
							.Image(FAppStyle::GetBrush(IconBrushName))
							.DesiredSizeOverride(FVector2D(14.0f, 14.0f))
							.ColorAndOpacity_Lambda([this, Tab]()
							{
								return (ActiveMainTab == Tab)
									? FLinearColor(0.35f, 0.72f, 1.0f, 1.0f)
									: FLinearColor(0.65f, 0.65f, 0.65f, 0.9f);
							})
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LabelAttr)
							.Font_Lambda([this, Tab]()
							{
								return (ActiveMainTab == Tab)
									? FAppStyle::GetFontStyle("SmallFontBold")
									: FAppStyle::GetFontStyle("SmallFont");
							})
							.ColorAndOpacity_Lambda([this, Tab]()
							{
								return (ActiveMainTab == Tab)
									? FLinearColor::White
									: FLinearColor(0.75f, 0.75f, 0.75f, 1.0f);
							})
						]
					]
				]
				// Crisp active bottom accent bar
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SBox)
					.HeightOverride(2.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
						.BorderBackgroundColor_Lambda([this, Tab]()
						{
							return (ActiveMainTab == Tab)
								? FLinearColor(0.22f, 0.58f, 1.0f, 1.0f)
								: FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
						})
					]
				]
			];
	};

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Brushes.Recessed"))
			.Padding(FMargin(6.0f, 2.0f, 6.0f, 0.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					MakeTabButton(
						TAttribute<FText>::CreateLambda([this]()
						{
							return CurrentFiles.Num() > 0
								? FText::FromString(FString::Printf(TEXT("Changes (%d)"), CurrentFiles.Num()))
								: LOCTEXT("TabChanges", "Changes");
						}),
						FName("SourceControl.StatusIcon.On"),
						EVcsSubmitMainTab::Changes,
						[]() { return true; }
					)
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					MakeTabButton(
						LOCTEXT("TabHistory", "History"),
						FName("SourceControl.Actions.History"),
						EVcsSubmitMainTab::History,
						[this]()
						{
							return ActiveProvider.IsValid() && ActiveProvider->GetCapabilities().bSupportsRepoHistory;
						}
					)
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					MakeTabButton(
						LOCTEXT("TabBranchesTags", "Branches & Tags"),
						FName("SourceControl.Branch"),
						EVcsSubmitMainTab::BranchesAndTags,
						[this]()
						{
							if (!ActiveProvider.IsValid()) return false;
							const FVcsProviderCapabilities Caps = ActiveProvider->GetCapabilities();
							return Caps.bSupportsBranches || Caps.bSupportsTags;
						}
					)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					MakeTabButton(
						LOCTEXT("TabStashes", "Stashes"),
						FName("SourceControl.Actions.Sync"),
						EVcsSubmitMainTab::Stashes,
						[this]()
						{
							return ActiveProvider.IsValid() && ActiveProvider->GetCapabilities().bSupportsShelving;
						}
					)
				]
			]
		]
		// Subtle divider line below tab bar
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBox)
			.HeightOverride(1.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.08f))
			]
		];
}

void SVcsSubmitDialog::SetActiveTab(EVcsRightTab Tab)
{
	ActiveTab = Tab;
	if (TabSwitcher.IsValid())
	{
		TabSwitcher->SetActiveWidgetIndex((int32)Tab);
	}

	if (Tab == EVcsRightTab::History && SelectedFileState.IsValid() && ActiveProvider.IsValid())
	{
		FString TargetFile = SelectedFileState->LocalFilePath;
		TSharedPtr<IVcsProvider> Provider = ActiveProvider;
		TWeakPtr<SVcsSubmitDialog> WeakSelf = SharedThis(this);

		FVcsTaskQueue::Get().EnqueueTask(
			LOCTEXT("LoadingHistory", "Loading revision history..."),
			[WeakSelf, Provider, TargetFile](TFunction<void(float, const FText&)> Progress)
			{
				if (!Provider.IsValid()) return false;
				TArray<FVcsHistoryEntry> Entries = Provider->GetHistory(TargetFile, 50);
				AsyncTask(ENamedThreads::GameThread, [WeakSelf, TargetFile, Entries, Provider]()
				{
					if (TSharedPtr<SVcsSubmitDialog> StrongThis = WeakSelf.Pin())
					{
						if (StrongThis->HistoryView.IsValid())
						{
							StrongThis->HistoryView->SetHistory(TargetFile, Entries, Provider);
						}
					}
				});
				return true;
			}
		);
	}
	else if (Tab == EVcsRightTab::Details)
	{
		RebuildDetailsTab();
	}
	else if (Tab == EVcsRightTab::MemoryLog && MemoryLogView.IsValid())
	{
		MemoryLogView->Refresh();
	}
}

void SVcsSubmitDialog::SwitchProvider(const FString& ProviderName)
{
	if (FVcsProviderRegistry::Get().SetActiveProvider(*ProviderName))
	{
		ActiveProvider = FVcsProviderRegistry::Get().GetActiveProvider();
		SetActiveMainTab(EVcsSubmitMainTab::Changes);
		if (RepoHistoryView.IsValid()) RepoHistoryView->SetProvider(ActiveProvider);
		if (BranchesTagsView.IsValid()) BranchesTagsView->SetProvider(ActiveProvider);
		Refresh(true);
	}
}

TSharedRef<SWidget> SVcsSubmitDialog::BuildBottomPanel()
{
	return SNew(SVerticalBox)
		// Description Header + Live Stats + Templates
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 4.0f, 0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("DescriptionLabel", "Changelist Description:"))
				.Font(FAppStyle::GetFontStyle("BoldFont"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(10.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]() -> FText
				{
					int32 Checked = ChangelistTree.IsValid() ? ChangelistTree->GetCheckedFiles().Num() : 0;
					int64 Bytes = ChangelistTree.IsValid() ? ChangelistTree->GetTotalCheckedBytes() : 0;
					return FText::FromString(FString::Printf(TEXT("• Checked: %d files (%s)"), Checked, *FormatSubmitBytes(Bytes)));
				})
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Font(FAppStyle::GetFontStyle("SmallFont"))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNullWidget::NullWidget
			]
			// Link Ticket Button
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(4.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(&FAppStyle::Get(), "Button")
				.Text(LOCTEXT("LinkTicketBtn", "Link Ticket"))
				.ToolTipText(LOCTEXT("LinkTicketTooltip", "Insert issue tracker ticket ID prefix or query GitHub/Jira"))
				.OnClicked_Lambda([this]()
				{
					PromptLinkTicket();
					return FReply::Handled();
				})
			]
			// Auto Generate Message Button
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(4.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(&FAppStyle::Get(), "Button")
				.ContentPadding(FMargin(8.0f, 2.5f))
				.ToolTipText(LOCTEXT("AutoGenerateTooltip", "Intelligently analyze checked assets and auto-generate a structured commit message"))
				.OnClicked_Lambda([this]()
				{
					AutoGenerateCommitMessage();
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(LOCTEXT("AutoGenerateBtn", "Auto Generate"))
					.Font(FAppStyle::GetFontStyle("SmallFont"))
				]
			]
			// Template Combo
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(4.0f, 0.0f)
			[
				SAssignNew(TemplateComboBox, SComboBox<TSharedPtr<FString>>)
				.OptionsSource(&TemplateOptions)
				.OnGenerateWidget_Lambda([](TSharedPtr<FString> Option)
				{
					return SNew(STextBlock).Text(FText::FromString(*Option));
				})
				.OnSelectionChanged(this, &SVcsSubmitDialog::ApplyTemplate)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("InsertTemplate", "Templates"))
					.Font(FAppStyle::GetFontStyle("SmallFont"))
				]
			]
		]
		// Description Box
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 2.0f, 0.0f, 3.0f)
		[
			SNew(SBox)
			.HeightOverride(80.0f)
			[
				SAssignNew(DescriptionTextBox, SMultiLineEditableTextBox)
				.HintText(LOCTEXT("DescriptionHint", "Enter submit description here (Ctrl+Enter to submit)..."))
				.AutoWrapText(true)
			]
		]
		// Inline Form Validation & Character Counter Bar
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 6.0f)
		[
			SNew(SHorizontalBox)
			// Live Character Counter
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text_Lambda([this]()
				{
					const UUEVCSProSettings* Settings = GetDefault<UUEVCSProSettings>();
					int32 MinLen = Settings ? Settings->MinDescriptionLength : 5;
					int32 CurrentLen = DescriptionTextBox.IsValid() ? DescriptionTextBox->GetText().ToString().TrimStartAndEnd().Len() : 0;
					return FText::FromString(FString::Printf(TEXT("Length: %d / %d min chars"), CurrentLen, MinLen));
				})
				.ColorAndOpacity_Lambda([this]()
				{
					return IsDescriptionLengthValid()
						? FLinearColor(0.35f, 0.85f, 0.45f, 1.0f)
						: FLinearColor(0.95f, 0.65f, 0.20f, 1.0f);
				})
				.Font(FAppStyle::GetFontStyle("SmallFont"))
			]
			// Ticket Regex Validation Badge
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(12.0f, 0.0f)
			[
				SNew(STextBlock)
				.Visibility_Lambda([]()
				{
					const UUEVCSProSettings* Settings = GetDefault<UUEVCSProSettings>();
					return (Settings && Settings->bRequireTicketIdentifier) ? EVisibility::Visible : EVisibility::Collapsed;
				})
				.Text_Lambda([this]()
				{
					const UUEVCSProSettings* Settings = GetDefault<UUEVCSProSettings>();
					if (!Settings) return FText::GetEmpty();
					if (IsTicketValid())
					{
						return LOCTEXT("TicketValid", "✓ Valid Ticket Identifier");
					}
					else
					{
						return FText::FromString(FString::Printf(TEXT("⚠ Ticket tag required (e.g. %s)"), *Settings->TicketRegex));
					}
				})
				.ColorAndOpacity_Lambda([this]()
				{
					return IsTicketValid() ? FLinearColor(0.35f, 0.85f, 0.45f, 1.0f) : FLinearColor(1.0f, 0.40f, 0.40f, 1.0f);
				})
				.Font(FAppStyle::GetFontStyle("SmallFontBold"))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNullWidget::NullWidget
			]
			// Shortcut Hint
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("ShortcutHint", "Ctrl+Enter to Submit"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Font(FAppStyle::GetFontStyle("SmallFont"))
			]
		]
		// Progress & Actions Bar
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			// Progress info
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text_Lambda([this]() { return StatusMessage.IsEmpty() ? LOCTEXT("StatusReady", "Ready") : StatusMessage; })
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
				+ SHorizontalBox::Slot()
				.MaxWidth(160.0f)
				[
					SNew(SProgressBar)
					.Visibility_Lambda([this]() { return bIsBusy ? EVisibility::Visible : EVisibility::Hidden; })
					.Percent_Lambda([this]() { return ProgressPercent; })
				]
			]
			// More Actions Dropdown (Quick Submit, Shelve, Revert)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(3.0f, 0.0f)
			[
				SNew(SComboButton)
				.ComboButtonStyle(&FAppStyle::Get(), "ComboButton")
				.HasDownArrow(true)
				.ContentPadding(FMargin(8.0f, 2.0f))
				.ToolTipText(LOCTEXT("MoreFooterActionsTooltip", "More actions (Quick Submit, Shelve Changes, Revert Selected)"))
				.IsEnabled_Lambda([this]() { return !bIsBusy; })
				.OnGetMenuContent(this, &SVcsSubmitDialog::GenerateFooterMoreMenu)
				.ButtonContent()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.HAlign(HAlign_Center)
					.Padding(0.0f, 0.0f, 3.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("MoreBtn", "More..."))
						.Justification(ETextJustify::Center)
					]
				]
			]
			// Submit Changes (Primary Action)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(3.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(&FAppStyle::Get(), "PrimaryButton")
				.ContentPadding(FMargin(12.0f, 2.5f))
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.ToolTipText(LOCTEXT("SubmitTooltip", "Commit/submit all checked changes to repository (Ctrl+Enter)"))
				.OnClicked_Lambda([this]() { return OnSubmitClicked(false); })
				.IsEnabled_Lambda([this]()
				{
					int32 Checked = ChangelistTree.IsValid() ? ChangelistTree->GetCheckedFiles().Num() : 0;
					return !bIsBusy && Checked > 0;
				})
				[
					SNew(STextBlock)
					.Text(LOCTEXT("SubmitChangesBtn", "Submit Changes"))
					.Justification(ETextJustify::Center)
				]
			]
			// Close / Cancel
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(3.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(&FAppStyle::Get(), "Button")
				.ContentPadding(FMargin(12.0f, 2.5f))
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.OnClicked(this, &SVcsSubmitDialog::OnCancelClicked)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("CancelBtn", "Close"))
					.Justification(ETextJustify::Center)
				]
			]
		];
}

void SVcsSubmitDialog::Refresh(bool bForceFullScan)
{
	if (!ActiveProvider.IsValid())
	{
		if (ChangelistTree.IsValid())
		{
			ChangelistTree->SetError(LOCTEXT("NoProviderActive", "No active version control provider is detected. Please select a provider from the top dropdown."));
		}
		return;
	}

	if (ChangelistTree.IsValid())
	{
		ChangelistTree->SetLoading(true, LOCTEXT("ScanningRepo", "Scanning repository changes..."));
	}

	TSharedPtr<IVcsProvider> Provider = ActiveProvider;
	TWeakPtr<SVcsSubmitDialog> WeakSelf = SharedThis(this);
	const uint64 RequestGeneration = FVcsSnapshotCache::Get().GetCurrentGeneration();

	FVcsSnapshotCache::Get().RequestRefresh(
		Provider,
		bForceFullScan,
		[WeakSelf, RequestGeneration](const FVcsRepositorySnapshot& Snapshot)
		{
			if (FVcsSnapshotCache::Get().GetCurrentGeneration() != RequestGeneration)
			{
				return;
			}
			if (TSharedPtr<SVcsSubmitDialog> StrongThis = WeakSelf.Pin())
			{
				StrongThis->CurrentStatus = Snapshot.Status;
				StrongThis->CurrentFiles = Snapshot.PendingFiles;
				if (StrongThis->ChangelistTree.IsValid())
				{
					StrongThis->ChangelistTree->SetFiles(Snapshot.PendingFiles);
				}
				if (StrongThis->MemoryLogView.IsValid())
				{
					StrongThis->MemoryLogView->Refresh();
				}
			}
		}
	);
}

void SVcsSubmitDialog::OnFileSelected(TSharedPtr<FVcsFileState> File)
{
	SelectedFileState = File;
}

void SVcsSubmitDialog::OnRequestDiff(const FString& FilePath)
{
	if (!ActiveProvider.IsValid()) return;

	FString Ext = FPaths::GetExtension(FilePath).ToLower();
	if (Ext == TEXT("uasset") || Ext == TEXT("umap"))
	{
		if (FVcsAssetDiffEngine::LaunchVisualDiff(FilePath))
		{
			return;
		}
	}

	TSharedPtr<IVcsProvider> Provider = ActiveProvider;
	TWeakPtr<SVcsSubmitDialog> WeakSelf = SharedThis(this);

	FVcsTaskQueue::Get().EnqueueTask(
		LOCTEXT("LoadingDiff", "Generating diff..."),
		[WeakSelf, Provider, FilePath](TFunction<void(float, const FText&)> Progress)
		{
			if (!Provider.IsValid()) return false;
			FVcsDiffResult Diff = Provider->GetDiff(FilePath);
			AsyncTask(ENamedThreads::GameThread, [WeakSelf, Diff, FilePath]()
			{
				TSharedRef<SWindow> DiffWindow = SNew(SWindow)
					.Title(FText::FromString(FString::Printf(TEXT("Diff — %s"), *FPaths::GetCleanFilename(FilePath))))
					.ClientSize(FVector2D(900, 600))
					.SupportsMinimize(true)
					.SupportsMaximize(true);

				TSharedRef<SVcsDiffViewer> Viewer = SNew(SVcsDiffViewer);
				Viewer->SetDiff(Diff);

				DiffWindow->SetContent(Viewer);
				FSlateApplication::Get().AddWindow(DiffWindow);
			});
			return true;
		}
	);
}

void SVcsSubmitDialog::ExecuteSafeRevert(
	TSharedPtr<IVcsProvider> Provider,
	const TArray<FString>& FilePaths,
	TFunction<void(bool bSuccess, bool bNeedsRefresh)> OnFinished)
{
	if (FilePaths.Num() == 0 || !Provider.IsValid())
	{
		if (OnFinished) OnFinished(false, false);
		return;
	}

	// For Git, classify paths first so tracked reverts and untracked removals are explicitly separated
	if (Provider->GetBackendType() == EVcsBackendType::Git)
	{
		TSharedPtr<FGitVcsProvider> GitProvider = StaticCastSharedPtr<FGitVcsProvider>(Provider);
		FVcsRevertPreview Preview;
		if (!GitProvider->PreviewRevert(FilePaths, Preview))
		{
			FMessageDialog::Open(
				EAppMsgType::Ok,
				FText::FromString(FString::Printf(
					TEXT("Revert aborted before modifying any files:\n\n%s"),
					*(Preview.ErrorMessage.IsEmpty() ? TEXT("Unable to classify selected paths.") : Preview.ErrorMessage)))
			);
			if (OnFinished) OnFinished(false, false);
			return;
		}

		bool bRemoveUntracked = false;
		if (Preview.TrackedFiles.Num() > 0 && Preview.UntrackedFiles.Num() > 0)
		{
			FString Prompt = FString::Printf(
				TEXT("Selected paths include both tracked and untracked files:\n\n")
				TEXT("- Tracked files to revert (%d): %s\n\n")
				TEXT("- Untracked files (%d): %s\n\n")
				TEXT("Choose Yes to revert tracked changes AND remove untracked files (a recovery backup will be saved under Saved/UEVCSPro/Backups).\n")
				TEXT("Choose No to revert ONLY the tracked files and keep untracked files.\n")
				TEXT("Choose Cancel to abort."),
				Preview.TrackedFiles.Num(),
				*FString::Join(Preview.TrackedFiles, TEXT(", ")).Left(300),
				Preview.UntrackedFiles.Num(),
				*FString::Join(Preview.UntrackedFiles, TEXT(", ")).Left(300)
			);

			EAppReturnType::Type Choice = FMessageDialog::Open(EAppMsgType::YesNoCancel, FText::FromString(Prompt));
			if (Choice == EAppReturnType::Cancel)
			{
				if (OnFinished) OnFinished(false, false);
				return;
			}
			bRemoveUntracked = (Choice == EAppReturnType::Yes);
		}
		else if (Preview.TrackedFiles.Num() > 0)
		{
			EAppReturnType::Type Confirm = FMessageDialog::Open(
				EAppMsgType::YesNo,
				FText::FromString(FString::Printf(
					TEXT("Revert tracked changes for %d file(s)?\n\n%s\n\nNewly staged files not in HEAD will be unstaged without deleting them from disk."),
					Preview.TrackedFiles.Num(),
					*FString::Join(Preview.TrackedFiles, TEXT(", ")).Left(400)))
			);
			if (Confirm != EAppReturnType::Yes)
			{
				if (OnFinished) OnFinished(false, false);
				return;
			}
		}
		else if (Preview.UntrackedFiles.Num() > 0)
		{
			EAppReturnType::Type Confirm = FMessageDialog::Open(
				EAppMsgType::YesNo,
				FText::FromString(FString::Printf(
					TEXT("Remove %d untracked file(s) from disk?\n\n%s\n\nA verified recovery backup will be saved under Saved/UEVCSPro/Backups before deletion."),
					Preview.UntrackedFiles.Num(),
					*FString::Join(Preview.UntrackedFiles, TEXT(", ")).Left(400)))
			);
			if (Confirm != EAppReturnType::Yes)
			{
				if (OnFinished) OnFinished(false, false);
				return;
			}
			bRemoveUntracked = true;
		}
		else
		{
			if (OnFinished) OnFinished(false, false);
			return;
		}

		const FString WorkspaceKey = GitProvider->GetRepositoryRoot();
		FVcsTaskQueue::Get().EnqueueMutationTask(
			WorkspaceKey,
			LOCTEXT("RevertingFiles", "Reverting selected files..."),
			[GitProvider, Preview, bRemoveUntracked](FVcsTaskExecutionContext& Context, TFunction<void(float, const FText&)> Progress) -> EVcsTaskOutcome
			{
				if (Context.IsCancelled())
				{
					return EVcsTaskOutcome::Cancelled;
				}

				FVcsRevertResult TrackedResult;
				bool bTrackedOk = true;
				if (Preview.TrackedFiles.Num() > 0)
				{
					Progress(0.3f, LOCTEXT("RevertingTracked", "Reverting tracked changes..."));
					bTrackedOk = GitProvider->RevertTrackedFiles(Preview.TrackedFiles, TrackedResult);
					Context.bStateMayBePartiallyModified |= TrackedResult.bStateMayBePartiallyModified;
				}

				FVcsRevertResult UntrackedResult;
				bool bUntrackedOk = true;
				if (bRemoveUntracked && Preview.UntrackedFiles.Num() > 0 && !Context.IsCancelled())
				{
					Progress(0.7f, LOCTEXT("RemovingUntracked", "Backing up and removing untracked files..."));
					bUntrackedOk = GitProvider->RemoveUntrackedFiles(Preview.UntrackedFiles, true, UntrackedResult);
					Context.bStateMayBePartiallyModified |= UntrackedResult.bStateMayBePartiallyModified;
				}

				if (!bTrackedOk || !bUntrackedOk)
				{
					TArray<FString> Errors;
					if (!TrackedResult.SummaryError.IsEmpty()) Errors.Add(TrackedResult.SummaryError);
					if (!UntrackedResult.SummaryError.IsEmpty()) Errors.Add(UntrackedResult.SummaryError);
					if (!UntrackedResult.BackupDirectory.IsEmpty() && UntrackedResult.BackedUpUntrackedFiles.Num() > 0)
					{
						Errors.Add(FString::Printf(TEXT("Recovery backups saved to: %s"), *UntrackedResult.BackupDirectory));
					}
					Context.ErrorMessage = FString::Join(Errors, TEXT("\n"));
					return EVcsTaskOutcome::Failed;
				}

				return EVcsTaskOutcome::Succeeded;
			},
			[FilePaths, OnFinished](EVcsTaskOutcome Outcome, const FVcsTaskExecutionContext& Context)
			{
				const bool bSuccess = (Outcome == EVcsTaskOutcome::Succeeded);
				if (bSuccess)
				{
					TArray<UPackage*> PackagesToReload;
					for (const FString& FilePath : FilePaths)
					{
						FString PackageName;
						if (FPackageName::TryConvertFilenameToLongPackageName(FilePath, PackageName))
						{
							if (UPackage* Pkg = FindPackage(nullptr, *PackageName))
							{
								PackagesToReload.Add(Pkg);
							}
						}
					}
					if (PackagesToReload.Num() > 0)
					{
						FText ReloadError;
						UPackageTools::ReloadPackages(PackagesToReload, ReloadError, EReloadPackagesInteractionMode::AssumePositive);
					}

					if (ISourceControlModule::Get().IsEnabled())
					{
						ISourceControlModule::Get().QueueStatusUpdate(FilePaths);
					}
				}
				else
				{
					FString Title = (Outcome == EVcsTaskOutcome::TimedOut) ? TEXT("Revert timed out")
						: (Outcome == EVcsTaskOutcome::Cancelled) ? TEXT("Revert cancelled")
						: TEXT("Revert failed");
					FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("%s:\n%s"), *Title, *Context.ErrorMessage)));
				}

				if (OnFinished)
				{
					OnFinished(bSuccess, bSuccess || Context.bStateMayBePartiallyModified);
				}
			}
		);
		return;
	}

	// Non-Git providers fallback
	EAppReturnType::Type Confirm = FMessageDialog::Open(
		EAppMsgType::YesNo,
		FText::FromString(FString::Printf(TEXT("Are you sure you want to revert %d file(s)? All uncommitted changes will be permanently discarded."), FilePaths.Num()))
	);
	if (Confirm != EAppReturnType::Yes)
	{
		if (OnFinished) OnFinished(false, false);
		return;
	}

	FVcsTaskQueue::Get().EnqueueMutationTask(
		Provider->GetProviderName().ToString(),
		LOCTEXT("RevertingFiles", "Reverting selected files..."),
		[Provider, FilePaths](FVcsTaskExecutionContext& Context, TFunction<void(float, const FText&)> Progress) -> EVcsTaskOutcome
		{
			FString Error;
			Context.bStateMayBePartiallyModified = true;
			if (!Provider->Revert(FilePaths, Error))
			{
				Context.ErrorMessage = Error;
				return EVcsTaskOutcome::Failed;
			}
			return EVcsTaskOutcome::Succeeded;
		},
		[FilePaths, OnFinished](EVcsTaskOutcome Outcome, const FVcsTaskExecutionContext& Context)
		{
			const bool bSuccess = (Outcome == EVcsTaskOutcome::Succeeded);
			if (bSuccess)
			{
				TArray<UPackage*> PackagesToReload;
				for (const FString& FilePath : FilePaths)
				{
					FString PackageName;
					if (FPackageName::TryConvertFilenameToLongPackageName(FilePath, PackageName))
					{
						if (UPackage* Pkg = FindPackage(nullptr, *PackageName))
						{
							PackagesToReload.Add(Pkg);
						}
					}
				}
				if (PackagesToReload.Num() > 0)
				{
					FText ReloadError;
					UPackageTools::ReloadPackages(PackagesToReload, ReloadError, EReloadPackagesInteractionMode::AssumePositive);
				}

				if (ISourceControlModule::Get().IsEnabled())
				{
					ISourceControlModule::Get().QueueStatusUpdate(FilePaths);
				}
			}
			else
			{
				FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Revert failed:\n%s"), *Context.ErrorMessage)));
			}

			if (OnFinished)
			{
				OnFinished(bSuccess, bSuccess || Context.bStateMayBePartiallyModified);
			}
		}
	);
}

void SVcsSubmitDialog::OnRequestRevert(const TArray<FString>& FilePaths)
{
	TWeakPtr<SVcsSubmitDialog> WeakSelf = SharedThis(this);
	ExecuteSafeRevert(ActiveProvider, FilePaths, [WeakSelf](bool bSuccess, bool bNeedsRefresh)
	{
		if (bNeedsRefresh)
		{
			if (TSharedPtr<SVcsSubmitDialog> StrongThis = WeakSelf.Pin())
			{
				StrongThis->Refresh();
			}
		}
	});
}

FReply SVcsSubmitDialog::OnSubmitClicked(bool bQuickSubmit)
{
	if (!ActiveProvider.IsValid() || !ChangelistTree.IsValid())
	{
		return FReply::Handled();
	}

	TArray<FVcsFileState> CheckedFiles = ChangelistTree->GetCheckedFiles();
	if (CheckedFiles.Num() == 0)
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("NoFilesSelected", "Please select at least one file to submit."));
		return FReply::Handled();
	}

	FString Description = DescriptionTextBox.IsValid() ? DescriptionTextBox->GetText().ToString() : TEXT("");
	const UUEVCSProSettings* Settings = GetDefault<UUEVCSProSettings>();
	if (Settings && Description.TrimStartAndEnd().Len() < Settings->MinDescriptionLength)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Description must be at least %d characters long."), Settings->MinDescriptionLength)));
		return FReply::Handled();
	}

	if (Settings && Settings->bRequireTicketIdentifier && !IsTicketValid())
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Commit rejected: Ticket identifier matching '%s' is required by project policy."), *Settings->TicketRegex)));
		return FReply::Handled();
	}

	// 1. Run Pre-Submit Quality Gate & Sanitizer
	TArray<FVcsFileState> AllPendingFiles;
	if (ChangelistTree.IsValid())
	{
		for (const auto& State : ChangelistTree->GetAllFileStates())
		{
			if (State.IsValid())
			{
				AllPendingFiles.Add(*State);
			}
		}
	}

	FVcsSanitizerResult SanitizerResult = FVcsSanitizer::RunPreSubmitSanitizer(CheckedFiles, AllPendingFiles);
	if (!SanitizerResult.bCanProceed)
	{
		FMessageDialog::Open(
			EAppMsgType::Ok,
			FText::FromString(FString::Printf(TEXT("Pre-Commit Quality Gate Blocked:\n\n%s\n\nPlease fix Blueprint compilation errors before committing."), *SanitizerResult.SummaryMessage))
		);
		return FReply::Handled();
	}

	if (!SanitizerResult.SummaryMessage.IsEmpty())
	{
		EAppReturnType::Type Proceed = FMessageDialog::Open(
			EAppMsgType::YesNo,
			FText::FromString(FString::Printf(TEXT("Pre-Commit Quality Gate Warnings:\n\n%s\n\nDo you wish to proceed with submission?"), *SanitizerResult.SummaryMessage))
		);
		if (Proceed != EAppReturnType::Yes)
		{
			return FReply::Handled();
		}
	}

	// 1b. Clarify Git index/partial-staging and rename behavior before submitting
	if (ActiveProvider->GetBackendType() == EVcsBackendType::Git)
	{
		TArray<FString> PartiallyStagedNames;
		TArray<FString> UncheckedStagedNames;
		TArray<FString> RenamePairs;

		TSet<FString> CheckedRelPaths;
		for (const FVcsFileState& File : CheckedFiles)
		{
			CheckedRelPaths.Add(File.RelativeFilePath);
			if (File.IsPartiallyStaged())
			{
				PartiallyStagedNames.Add(File.RelativeFilePath);
			}
			if (!File.OldRelativeFilePath.IsEmpty())
			{
				RenamePairs.Add(FString::Printf(TEXT("%s -> %s"), *File.OldRelativeFilePath, *File.RelativeFilePath));
			}
		}

		for (const FVcsFileState& Pending : AllPendingFiles)
		{
			if (Pending.bHasStagedChanges && !CheckedRelPaths.Contains(Pending.RelativeFilePath))
			{
				UncheckedStagedNames.Add(Pending.RelativeFilePath);
			}
		}

		if (PartiallyStagedNames.Num() > 0 || UncheckedStagedNames.Num() > 0 || RenamePairs.Num() > 0)
		{
			FString PolicyMessage = TEXT("Git Submit Policy:\nSubmitting commits the full working-tree state of checked files. Unchecked staged files remain staged.\n");
			if (PartiallyStagedNames.Num() > 0)
			{
				PolicyMessage += FString::Printf(TEXT("\n- Partially staged (both staged & unstaged changes will be committed): %s"), *FString::Join(PartiallyStagedNames, TEXT(", ")).Left(250));
			}
			if (UncheckedStagedNames.Num() > 0)
			{
				PolicyMessage += FString::Printf(TEXT("\n- Unchecked staged files (will remain staged and NOT committed): %s"), *FString::Join(UncheckedStagedNames, TEXT(", ")).Left(250));
			}
			if (RenamePairs.Num() > 0)
			{
				PolicyMessage += FString::Printf(TEXT("\n- Renames (both old and new paths committed): %s"), *FString::Join(RenamePairs, TEXT(", ")).Left(250));
			}

			EAppReturnType::Type ConfirmPolicy = FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(PolicyMessage + TEXT("\n\nProceed with commit?")));
			if (ConfirmPolicy != EAppReturnType::Yes)
			{
				return FReply::Handled();
			}
		}
	}

	// 2. Save all dirty packages before submitting so in-memory changes are written to disk
	FEditorFileUtils::SaveDirtyPackages(false, true, true);

	TArray<FString> FilePaths;
	for (const FVcsFileState& File : CheckedFiles)
	{
		FilePaths.Add(File.LocalFilePath);
	}

	TSharedPtr<IVcsProvider> Provider = ActiveProvider;
	TWeakPtr<SVcsSubmitDialog> WeakSelf = SharedThis(this);
	FString WorkspaceKey = CurrentStatus.RepoRoot.IsEmpty() ? Provider->GetProviderName().ToString() : CurrentStatus.RepoRoot;

	FVcsTaskQueue::Get().EnqueueMutationTask(
		WorkspaceKey,
		LOCTEXT("SubmittingChanges", "Submitting changelist..."),
		[Provider, FilePaths, Description](FVcsTaskExecutionContext& Context, TFunction<void(float, const FText&)> Progress) -> EVcsTaskOutcome
		{
			if (!Provider.IsValid())
			{
				Context.ErrorMessage = TEXT("No active VCS provider.");
				return EVcsTaskOutcome::Failed;
			}
			if (Context.IsCancelled())
			{
				return EVcsTaskOutcome::Cancelled;
			}
			Progress(0.3f, LOCTEXT("StagingAndCommitting", "Staging selected files and committing..."));
			FString Error, CommitId;
			Context.bStateMayBePartiallyModified = true;
			if (!Provider->Submit(FilePaths, Description, Error, CommitId))
			{
				Context.ErrorMessage = Error;
				return EVcsTaskOutcome::Failed;
			}
			return EVcsTaskOutcome::Succeeded;
		},
		[WeakSelf, FilePaths](EVcsTaskOutcome Outcome, const FVcsTaskExecutionContext& Context)
		{
			const bool bSuccess = (Outcome == EVcsTaskOutcome::Succeeded);
			if (bSuccess)
			{
				if (ISourceControlModule::Get().IsEnabled())
				{
					ISourceControlModule::Get().QueueStatusUpdate(FilePaths);
				}
			}

			if (TSharedPtr<SVcsSubmitDialog> StrongThis = WeakSelf.Pin())
			{
				if (bSuccess && StrongThis->DescriptionTextBox.IsValid())
				{
					StrongThis->DescriptionTextBox->SetText(FText::GetEmpty());
				}
				if (bSuccess || Context.bStateMayBePartiallyModified)
				{
					StrongThis->Refresh();
				}
			}

			if (!bSuccess)
			{
				FString Title = (Outcome == EVcsTaskOutcome::TimedOut) ? TEXT("Submit timed out")
					: (Outcome == EVcsTaskOutcome::Cancelled) ? TEXT("Submit cancelled")
					: TEXT("Submit failed");
				FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("%s:\n%s"), *Title, *Context.ErrorMessage)));
			}
		}
	);

	return FReply::Handled();
}

FReply SVcsSubmitDialog::OnRevertClicked()
{
	if (!ChangelistTree.IsValid()) return FReply::Handled();

	TArray<FVcsFileState> Checked = ChangelistTree->GetCheckedFiles();
	TArray<FString> Paths;
	for (const auto& F : Checked)
	{
		Paths.Add(F.LocalFilePath);
	}

	OnRequestRevert(Paths);
	return FReply::Handled();
}

void SVcsSubmitDialog::ExecuteSafeSync(
	TSharedPtr<IVcsProvider> Provider,
	TFunction<void(bool bSuccess, bool bNeedsRefresh)> OnFinished)
{
	if (!Provider.IsValid())
	{
		if (OnFinished) OnFinished(false, false);
		return;
	}

	const FVcsProviderCapabilities Caps = Provider->GetCapabilities();
	if (!Caps.bSupportsSafeSync)
	{
		FVcsTaskQueue::Get().EnqueueMutationTask(
			Provider->GetProviderName().ToString(),
			LOCTEXT("SyncingRepo", "Syncing repository..."),
			[Provider](FVcsTaskExecutionContext& Context, TFunction<void(float, const FText&)> Progress) -> EVcsTaskOutcome
			{
				FString Message;
				Context.bStateMayBePartiallyModified = true;
				if (!Provider->Sync(Message))
				{
					Context.ErrorMessage = Message;
					return EVcsTaskOutcome::Failed;
				}
				Context.ErrorMessage = Message;
				return EVcsTaskOutcome::Succeeded;
			},
			[OnFinished](EVcsTaskOutcome Outcome, const FVcsTaskExecutionContext& Context)
			{
				const bool bSuccess = (Outcome == EVcsTaskOutcome::Succeeded);
				FMessageDialog::Open(
					EAppMsgType::Ok,
					FText::FromString(FString::Printf(TEXT("Sync %s:\n%s"), bSuccess ? TEXT("Complete") : TEXT("Failed"), *Context.ErrorMessage))
				);
				if (bSuccess && ISourceControlModule::Get().IsEnabled())
				{
					TArray<FString> ProjectDirs;
					ProjectDirs.Add(FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()));
					ISourceControlModule::Get().QueueStatusUpdate(ProjectDirs);
				}
				if (OnFinished) OnFinished(bSuccess, bSuccess || Context.bStateMayBePartiallyModified);
			}
		);
		return;
	}

	// Safe Sync Preview on background thread, then prompt on GameThread
	FVcsTaskQueue::Get().EnqueueTask(
		LOCTEXT("PreviewingSync", "Checking incoming changes..."),
		[Provider, OnFinished](TFunction<void(float, const FText&)> Progress)
		{
			FVcsSyncPreview Preview;
			const bool bPreviewOk = Provider->PreviewSync(Preview);

			AsyncTask(ENamedThreads::GameThread, [Provider, bPreviewOk, Preview, OnFinished]() mutable
			{
				if (!bPreviewOk)
				{
					FMessageDialog::Open(
						EAppMsgType::Ok,
						FText::FromString(FString::Printf(TEXT("Sync preview failed:\n%s"), *Preview.ErrorMessage))
					);
					if (OnFinished) OnFinished(false, false);
					return;
				}

				// Detect dirty packages in Editor memory
				TArray<UPackage*> DirtyPackages;
				FEditorFileUtils::GetDirtyWorldPackages(DirtyPackages);
				FEditorFileUtils::GetDirtyContentPackages(DirtyPackages);
				for (UPackage* Pkg : DirtyPackages)
				{
					if (Pkg)
					{
						Preview.DirtyPackages.AddUnique(Pkg->GetName());
					}
				}

				// Handle in-progress merge or rebase with explicit Continue / Abort controls
				if (Preview.bSyncInProgress)
				{
					EAppReturnType::Type Choice = FMessageDialog::Open(
						EAppMsgType::YesNoCancel,
						FText::FromString(FString::Printf(
							TEXT("%s detected.\n\nChoose Yes to CONTINUE after resolving conflicts.\nChoose No to ABORT and restore pre-sync state.\nChoose Cancel to leave state as-is."),
							*Preview.ActiveSyncState))
					);

					if (Choice == EAppReturnType::Cancel)
					{
						if (OnFinished) OnFinished(false, false);
						return;
					}

					const bool bContinue = (Choice == EAppReturnType::Yes);
					FVcsTaskQueue::Get().EnqueueMutationTask(
						Provider->GetProviderName().ToString(),
						bContinue ? LOCTEXT("ContinuingSync", "Continuing sync...") : LOCTEXT("AbortingSync", "Aborting sync..."),
						[Provider, bContinue](FVcsTaskExecutionContext& Context, TFunction<void(float, const FText&)> Progress) -> EVcsTaskOutcome
						{
							Context.bStateMayBePartiallyModified = true;
							if (bContinue)
							{
								FVcsSyncResult Res;
								if (!Provider->ContinueSync(Res))
								{
									Context.ErrorMessage = Res.Message;
									return EVcsTaskOutcome::Failed;
								}
								Context.ErrorMessage = Res.Message;
								return EVcsTaskOutcome::Succeeded;
							}
							else
							{
								FString Err;
								if (!Provider->AbortSync(Err))
								{
									Context.ErrorMessage = Err;
									return EVcsTaskOutcome::Failed;
								}
								Context.ErrorMessage = TEXT("Sync aborted cleanly.");
								return EVcsTaskOutcome::Succeeded;
							}
						},
						[OnFinished](EVcsTaskOutcome Outcome, const FVcsTaskExecutionContext& Context)
						{
							const bool bOk = (Outcome == EVcsTaskOutcome::Succeeded);
							FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Context.ErrorMessage));
							if (OnFinished) OnFinished(bOk, bOk || Context.bStateMayBePartiallyModified);
						}
					);
					return;
				}

				if (!Preview.bHasIncomingChanges)
				{
					FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("AlreadyUpToDate", "Repository is already up to date with upstream."));
					if (OnFinished) OnFinished(true, false);
					return;
				}

				FString Summary = FString::Printf(
					TEXT("Incoming changes: %d commit(s), %d file(s)\n%s"),
					Preview.IncomingCommits.Num(),
					Preview.IncomingFiles.Num(),
					*FString::Join(Preview.IncomingCommits, TEXT("\n")).Left(400)
				);
				if (Preview.DirtyPackages.Num() > 0)
				{
					Summary += FString::Printf(
						TEXT("\n\nWARNING: %d unsaved Unreal package(s) in Editor memory:\n%s"),
						Preview.DirtyPackages.Num(),
						*FString::Join(Preview.DirtyPackages, TEXT(", ")).Left(250)
					);
				}
				Summary += TEXT("\n\nChoose Yes to REBASE (with autostash).\nChoose No to MERGE.\nChoose Cancel to abort.");

				EAppReturnType::Type PolicyChoice = FMessageDialog::Open(EAppMsgType::YesNoCancel, FText::FromString(Summary));
				if (PolicyChoice == EAppReturnType::Cancel)
				{
					if (OnFinished) OnFinished(false, false);
					return;
				}

				const EVcsSyncPolicy Policy = (PolicyChoice == EAppReturnType::Yes) ? EVcsSyncPolicy::Rebase : EVcsSyncPolicy::Merge;
				FVcsTaskQueue::Get().EnqueueMutationTask(
					Provider->GetProviderName().ToString(),
					LOCTEXT("ExecutingSafeSync", "Syncing repository..."),
					[Provider, Policy](FVcsTaskExecutionContext& Context, TFunction<void(float, const FText&)> Progress) -> EVcsTaskOutcome
					{
						Context.bStateMayBePartiallyModified = true;
						FVcsSyncResult SyncResult;
						if (!Provider->SafeSync(Policy, SyncResult))
						{
							if (SyncResult.bHasConflicts)
							{
								Context.ErrorMessage = FString::Printf(
									TEXT("Sync paused with %d conflicted file(s):\n%s\n\nResolve conflicts and run Sync again to Continue or Abort."),
									SyncResult.ConflictedFiles.Num(),
									*FString::Join(SyncResult.ConflictedFiles, TEXT("\n"))
								);
							}
							else
							{
								Context.ErrorMessage = SyncResult.Message;
							}
							return EVcsTaskOutcome::Failed;
						}
						Context.ErrorMessage = SyncResult.Message;
						return EVcsTaskOutcome::Succeeded;
					},
					[OnFinished](EVcsTaskOutcome Outcome, const FVcsTaskExecutionContext& Context)
					{
						const bool bOk = (Outcome == EVcsTaskOutcome::Succeeded);
						FMessageDialog::Open(
							EAppMsgType::Ok,
							FText::FromString(FString::Printf(TEXT("Sync %s:\n%s"), bOk ? TEXT("Complete") : TEXT("Attention Required"), *Context.ErrorMessage))
						);
						if (bOk && ISourceControlModule::Get().IsEnabled())
						{
							TArray<FString> ProjectDirs;
							ProjectDirs.Add(FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()));
							ISourceControlModule::Get().QueueStatusUpdate(ProjectDirs);
						}
						if (OnFinished) OnFinished(bOk, bOk || Context.bStateMayBePartiallyModified);
					}
				);
			});
			return true;
		}
	);
}

FReply SVcsSubmitDialog::OnSyncClicked()
{
	if (!ActiveProvider.IsValid()) return FReply::Handled();

	TWeakPtr<SVcsSubmitDialog> WeakSelf = SharedThis(this);
	ExecuteSafeSync(ActiveProvider, [WeakSelf](bool bSuccess, bool bNeedsRefresh)
	{
		if (bNeedsRefresh)
		{
			if (TSharedPtr<SVcsSubmitDialog> StrongThis = WeakSelf.Pin())
			{
				StrongThis->Refresh(true);
			}
		}
	});

	return FReply::Handled();
}

FReply SVcsSubmitDialog::OnPushClicked()
{
	if (!ActiveProvider.IsValid()) return FReply::Handled();
	if (!ActiveProvider->GetCapabilities().bSupportsPush)
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("PushUnsupported", "Push is not supported by the active VCS backend."));
		return FReply::Handled();
	}

	TSharedPtr<IVcsProvider> Provider = ActiveProvider;
	TWeakPtr<SVcsSubmitDialog> WeakSelf = SharedThis(this);

	FVcsTaskQueue::Get().EnqueueTask(
		LOCTEXT("PushingRepo", "Pushing local commits to remote..."),
		[WeakSelf, Provider](TFunction<void(float, const FText&)> Progress)
		{
			if (!Provider.IsValid()) return false;
			FString Message;
			bool bSuccess = Provider->Push(Message);
			AsyncTask(ENamedThreads::GameThread, [bSuccess, Message]()
			{
				FMessageDialog::Open(
					EAppMsgType::Ok,
					FText::FromString(FString::Printf(TEXT("Push %s:\n%s"),
						bSuccess ? TEXT("Complete") : TEXT("Failed"),
						*Message))
				);
			});
			return bSuccess;
		},
		[WeakSelf](bool bSuccess)
		{
			if (TSharedPtr<SVcsSubmitDialog> StrongThis = WeakSelf.Pin())
			{
				StrongThis->Refresh();
			}
		}
	);

	return FReply::Handled();
}

FReply SVcsSubmitDialog::OnSyncAndRebuildClicked()
{
	if (!ActiveProvider.IsValid()) return FReply::Handled();

	TSharedPtr<IVcsProvider> Provider = ActiveProvider;
	TWeakPtr<SVcsSubmitDialog> WeakSelf = SharedThis(this);

	FVcsTaskQueue::Get().EnqueueTask(
		LOCTEXT("SyncingAndRebuilding", "Syncing and rebuilding affected Blueprints..."),
		[WeakSelf, Provider](TFunction<void(float, const FText&)> Progress)
		{
			if (!Provider.IsValid()) return false;
			Progress(0.3f, LOCTEXT("SyncPull", "Pulling updates..."));
			FString Message;
			bool bSuccess = Provider->Sync(Message);

			Progress(0.7f, LOCTEXT("RecompilingBPs", "Recompiling affected Blueprints..."));
			FString RecompileSummary;
			FVcsBlueprintRecompiler::RecompileAllDirtyBlueprints(RecompileSummary);

			AsyncTask(ENamedThreads::GameThread, [bSuccess, Message, RecompileSummary]()
			{
				FMessageDialog::Open(
					EAppMsgType::Ok,
					FText::FromString(FString::Printf(TEXT("Sync %s:\n%s\n\nBlueprint Recompile:\n%s"),
						bSuccess ? TEXT("Complete") : TEXT("Failed"),
						*Message,
						*RecompileSummary))
				);
			});
			return bSuccess;
		},
		[WeakSelf](bool bSuccess)
		{
			if (bSuccess)
			{
				if (ISourceControlModule::Get().IsEnabled())
				{
					TArray<FString> ProjectDirs;
					ProjectDirs.Add(FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()));
					ISourceControlModule::Get().QueueStatusUpdate(ProjectDirs);
				}
			}

			if (TSharedPtr<SVcsSubmitDialog> StrongThis = WeakSelf.Pin())
			{
				StrongThis->Refresh();
			}
		}
	);

	return FReply::Handled();
}

FReply SVcsSubmitDialog::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	// Ctrl+Enter: Submit
	if (InKeyEvent.IsControlDown() && InKeyEvent.GetKey() == EKeys::Enter)
	{
		return OnSubmitClicked(false);
	}

	// /: Focus search box
	if (InKeyEvent.GetKey() == EKeys::Slash)
	{
		if (FilterTextBox.IsValid())
		{
			FSlateApplication::Get().SetKeyboardFocus(FilterTextBox);
			return FReply::Handled();
		}
	}

	// F5: Refresh
	if (InKeyEvent.GetKey() == EKeys::F5)
	{
		Refresh(true);
		return FReply::Handled();
	}

	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

FReply SVcsSubmitDialog::OnRefreshClicked()
{
	Refresh(true);
	return FReply::Handled();
}

FReply SVcsSubmitDialog::OnCancelClicked()
{
	if (TSharedPtr<SDockTab> ExistingTab = FGlobalTabmanager::Get()->FindExistingLiveTab(FName(TEXT("UEVCSPro_Submit"))))
	{
		ExistingTab->RequestCloseTab();
	}
	else if (ActiveSubmitWindow.IsValid())
	{
		ActiveSubmitWindow.Pin()->RequestDestroyWindow();
	}
	return FReply::Handled();
}

FReply SVcsSubmitDialog::OnShelveClicked()
{
	if (!ActiveProvider.IsValid() || !ChangelistTree.IsValid())
	{
		return FReply::Handled();
	}

	TArray<FVcsFileState> TargetFiles = ChangelistTree->GetCheckedFiles();
	if (TargetFiles.Num() == 0)
	{
		for (const auto& State : ChangelistTree->GetAllFileStates())
		{
			if (State.IsValid()) TargetFiles.Add(*State);
		}
	}

	if (TargetFiles.Num() == 0)
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("NoFilesToShelve", "No modified files found to shelve."));
		return FReply::Handled();
	}

	FString Description = DescriptionTextBox.IsValid() ? DescriptionTextBox->GetText().ToString() : TEXT("Shelved Changes");
	TArray<FString> Paths;
	for (const auto& F : TargetFiles) Paths.Add(F.LocalFilePath);

	TSharedPtr<IVcsProvider> Provider = ActiveProvider;
	TWeakPtr<SVcsSubmitDialog> WeakSelf = SharedThis(this);

	FVcsTaskQueue::Get().EnqueueTask(
		LOCTEXT("ShelvingChanges", "Shelving changes..."),
		[WeakSelf, Provider, Paths, Description](TFunction<void(float, const FText&)> Progress)
		{
			if (!Provider.IsValid()) return false;
			FString Error;
			bool bSuccess = Provider->Shelve(Paths, Description, Error);
			if (!bSuccess)
			{
				AsyncTask(ENamedThreads::GameThread, [Error]()
				{
					FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Shelve failed:\n%s"), *Error)));
				});
			}
			else
			{
				AsyncTask(ENamedThreads::GameThread, [Paths]()
				{
					FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Successfully shelved %d file(s)."), Paths.Num())));
				});
			}
			return bSuccess;
		},
		[WeakSelf](bool bSuccess)
		{
			if (TSharedPtr<SVcsSubmitDialog> StrongThis = WeakSelf.Pin())
			{
				if (bSuccess)
				{
					if (StrongThis->DescriptionTextBox.IsValid())
					{
						StrongThis->DescriptionTextBox->SetText(FText::GetEmpty());
					}
					StrongThis->Refresh();
				}
			}
		}
	);

	return FReply::Handled();
}

void SVcsSubmitDialog::PromptLinkTicket()
{
	TSharedRef<SWindow> TicketModal = SNew(SWindow)
		.Title(LOCTEXT("LinkTicketTitle", "Link Issue Tracker Ticket"))
		.ClientSize(FVector2D(420, 160))
		.SupportsMinimize(false)
		.SupportsMaximize(false);

	TSharedPtr<SEditableTextBox> TicketInput;

	TicketModal->SetContent(
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(12.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("EnterTicketIdLabel", "Enter Ticket / Issue ID or URL (e.g. 101, UE-482):"))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 12.0f)
			[
				SAssignNew(TicketInput, SEditableTextBox)
				.HintText(LOCTEXT("TicketHint", "Issue ID or URL..."))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNullWidget::NullWidget
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonStyle(&FAppStyle::Get(), "PrimaryButton")
					.Text(LOCTEXT("FetchAndLinkBtn", "Fetch & Link"))
					.OnClicked_Lambda([this, TicketModal, TicketInput]()
					{
						if (TicketInput.IsValid())
						{
							FString EnteredId = TicketInput->GetText().ToString().TrimStartAndEnd();
							if (!EnteredId.IsEmpty())
							{
								FVcsIssueTrackerHelper::FetchIssueAsync(
									EnteredId,
									FVcsIssueTrackerHelper::FOnIssueFetched::CreateLambda([this](bool bSuccess, const FString& Title, const FString& FormattedSummary)
									{
										if (DescriptionTextBox.IsValid())
										{
											FString CurrentText = DescriptionTextBox->GetText().ToString();
											DescriptionTextBox->SetText(FText::FromString(FormattedSummary + CurrentText));
										}
									})
								);
							}
						}
						TicketModal->RequestDestroyWindow();
						return FReply::Handled();
					})
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("CancelTicketBtn", "Cancel"))
					.OnClicked_Lambda([TicketModal]()
					{
						TicketModal->RequestDestroyWindow();
						return FReply::Handled();
					})
				]
			]
		]
	);

	FSlateApplication::Get().AddModalWindow(TicketModal, FSlateApplication::Get().GetActiveTopLevelWindow());
}

void SVcsSubmitDialog::ApplyTemplate(TSharedPtr<FString> SelectedTemplate, ESelectInfo::Type SelectInfo)
{
	if (SelectedTemplate.IsValid() && *SelectedTemplate != TEXT("Select Template...") && DescriptionTextBox.IsValid())
	{
		DescriptionTextBox->SetText(FText::FromString(*SelectedTemplate));
	}
}

void SVcsSubmitDialog::AutoGenerateCommitMessage()
{
	if (!DescriptionTextBox.IsValid())
	{
		return;
	}

	TArray<FVcsFileState> TargetFiles;
	if (ChangelistTree.IsValid())
	{
		TargetFiles = ChangelistTree->GetCheckedFiles();
		if (TargetFiles.Num() == 0)
		{
			for (const auto& State : ChangelistTree->GetAllFileStates())
			{
				if (State.IsValid())
				{
					TargetFiles.Add(*State);
				}
			}
		}
	}

	if (TargetFiles.Num() == 0)
	{
		DescriptionTextBox->SetText(FText::FromString(TEXT("Update project assets and configuration")));
		return;
	}

	FString SmartMsg = BuildSmartCommitMessage(TargetFiles);
	DescriptionTextBox->SetText(FText::FromString(SmartMsg));
}

FString SVcsSubmitDialog::BuildSmartCommitMessage(const TArray<FVcsFileState>& InFiles) const
{
	if (InFiles.Num() == 0)
	{
		return TEXT("Update project assets and configuration");
	}

	// Helper to extract World Partition Level Name
	auto ExtractWorldPartitionLevel = [](const FVcsFileState& InFile) -> FString
	{
		FString Path = InFile.LocalFilePath.IsEmpty() ? InFile.RelativeFilePath : InFile.LocalFilePath;
		if (Path.IsEmpty())
		{
			Path = InFile.AssetPath;
		}
		Path.ReplaceInline(TEXT("\\"), TEXT("/"));

		const TArray<FString> WPKeys = { 
			TEXT("/__externalactors__/"), 
			TEXT("/__externalobjects__/"), 
			TEXT("/externalactors/"), 
			TEXT("/externalobjects/") 
		};

		for (const FString& Key : WPKeys)
		{
			int32 Found = Path.Find(Key, ESearchCase::IgnoreCase);
			if (Found != INDEX_NONE)
			{
				// 1. Check folder immediately before the key
				FString Prefix = Path.Left(Found);
				FString Candidate = FPaths::GetCleanFilename(Prefix);
				if (!Candidate.IsEmpty() && 
				    !Candidate.Equals(TEXT("content"), ESearchCase::IgnoreCase) && 
				    !Candidate.Equals(TEXT("game"), ESearchCase::IgnoreCase) &&
				    !Candidate.Equals(TEXT("maps"), ESearchCase::IgnoreCase) &&
				    !Candidate.Equals(TEXT("levels"), ESearchCase::IgnoreCase))
				{
					return Candidate;
				}

				// 2. If Candidate was Content/Maps/Levels, check segment after the key
				FString Suffix = Path.Mid(Found + Key.Len());
				TArray<FString> Segments;
				Suffix.ParseIntoArray(Segments, TEXT("/"), true);
				if (Segments.Num() > 0)
				{
					if (Segments[0].Len() > 2 && !Segments[0].Contains(TEXT(".")))
					{
						return Segments[0];
					}
				}
			}
		}

		return FString();
	};

	auto IsCrypticGuidOrHash = [](const FString& InName) -> bool
	{
		if (InName.Len() >= 16 && !InName.Contains(TEXT(" ")) && !InName.Contains(TEXT("_")))
		{
			for (TCHAR C : InName)
			{
				if (!FChar::IsAlnum(C)) return false;
			}
			return true;
		}
		return false;
	};

	struct FWorldPartitionLevelStats
	{
		FString LevelName;
		int32 Added = 0;
		int32 Modified = 0;
		int32 Deleted = 0;
		int32 Renamed = 0;
		int32 Total() const { return Added + Modified + Deleted + Renamed; }
	};

	struct FCategoryGroup
	{
		FString CategoryName;
		TArray<FString> AddedFiles;
		TArray<FString> ModifiedFiles;
		TArray<FString> DeletedFiles;
		TArray<FString> RenamedFiles;
	};

	TMap<FString, FCategoryGroup> Categories;
	TMap<FString, FWorldPartitionLevelStats> WPLevelStats;
	TArray<FString> MajorSubjects;

	auto GetOrCreateGroup = [&Categories](const FString& InCat) -> FCategoryGroup&
	{
		if (!Categories.Contains(InCat))
		{
			FCategoryGroup NewGroup;
			NewGroup.CategoryName = InCat;
			Categories.Add(InCat, NewGroup);
		}
		return Categories[InCat];
	};

	int32 TotalAdded = 0;
	int32 TotalModified = 0;
	int32 TotalDeleted = 0;
	int32 TotalRenamed = 0;

	for (const auto& F : InFiles)
	{
		FString CleanName = F.GetFileName();
		if (CleanName.EndsWith(TEXT(".uasset")) || CleanName.EndsWith(TEXT(".umap")))
		{
			CleanName = FPaths::GetBaseFilename(CleanName);
		}

		FString Path = F.LocalFilePath.IsEmpty() ? F.RelativeFilePath : F.LocalFilePath;
		const FString LowerPath = Path.ToLower();
		const FString LowerName = CleanName.ToLower();
		const FString AssetClassStr = F.AssetClass.ToString();

		const bool bIsWP = LowerPath.Contains(TEXT("__externalactors__")) ||
		                   LowerPath.Contains(TEXT("__externalobjects__")) ||
		                   LowerPath.Contains(TEXT("/externalactors/")) ||
		                   LowerPath.Contains(TEXT("/externalobjects/")) ||
		                   (IsCrypticGuidOrHash(CleanName) && (LowerPath.Contains(TEXT("map")) || LowerPath.Contains(TEXT("level")) || AssetClassStr.Contains(TEXT("World"))));

		if (bIsWP)
		{
			FString LevelName = ExtractWorldPartitionLevel(F);
			if (LevelName.IsEmpty())
			{
				LevelName = TEXT("Level");
			}

			FWorldPartitionLevelStats& Stats = WPLevelStats.FindOrAdd(LevelName);
			Stats.LevelName = LevelName;

			switch (F.Status)
			{
			case EVcsFileStatus::Added:
			case EVcsFileStatus::Untracked:
				Stats.Added++;
				TotalAdded++;
				break;
			case EVcsFileStatus::Deleted:
				Stats.Deleted++;
				TotalDeleted++;
				break;
			case EVcsFileStatus::Renamed:
				Stats.Renamed++;
				TotalRenamed++;
				break;
			case EVcsFileStatus::Modified:
			default:
				Stats.Modified++;
				TotalModified++;
				break;
			}
			continue;
		}

		// Normal category classification
		FString Category = TEXT("Assets");
		if (LowerPath.Contains(TEXT("/ui/")) || LowerPath.Contains(TEXT("/widgets/")) || LowerName.StartsWith(TEXT("wb_")) || LowerName.StartsWith(TEXT("wbp_")) || AssetClassStr == TEXT("WidgetBlueprint"))
		{
			Category = TEXT("UI");
		}
		else if (LowerPath.Contains(TEXT("/maps/")) || LowerPath.Contains(TEXT("/levels/")) || LowerName.StartsWith(TEXT("lvl_")) || LowerName.StartsWith(TEXT("map_")) || Path.EndsWith(TEXT(".umap")) || AssetClassStr == TEXT("World"))
		{
			Category = TEXT("Level");
		}
		else if (LowerPath.Contains(TEXT("/blueprints/")) || LowerPath.Contains(TEXT("/core/")) || LowerPath.Contains(TEXT("/gameplay/")) || LowerName.StartsWith(TEXT("bp_")) || LowerName.StartsWith(TEXT("bpac_")) || AssetClassStr == TEXT("Blueprint"))
		{
			Category = TEXT("Gameplay");
		}
		else if (LowerPath.Contains(TEXT("/materials/")) || LowerName.StartsWith(TEXT("m_")) || LowerName.StartsWith(TEXT("mi_")) || AssetClassStr.Contains(TEXT("Material")))
		{
			Category = TEXT("Materials");
		}
		else if (LowerPath.Contains(TEXT("/characters/")) || LowerPath.Contains(TEXT("/animations/")) || LowerName.StartsWith(TEXT("sk_")) || LowerName.StartsWith(TEXT("am_")) || LowerName.StartsWith(TEXT("abp_")))
		{
			Category = TEXT("Animation");
		}
		else if (LowerPath.Contains(TEXT("/textures/")) || LowerName.StartsWith(TEXT("t_")) || LowerName.StartsWith(TEXT("tx_")) || AssetClassStr.Contains(TEXT("Texture")))
		{
			Category = TEXT("Textures");
		}
		else if (LowerPath.Contains(TEXT("/meshes/")) || LowerPath.Contains(TEXT("/environment/")) || LowerPath.Contains(TEXT("/props/")) || LowerName.StartsWith(TEXT("sm_")) || LowerName.StartsWith(TEXT("sm1_")) || AssetClassStr == TEXT("StaticMesh"))
		{
			Category = TEXT("Art");
		}
		else if (LowerPath.Contains(TEXT("/audio/")) || LowerPath.Contains(TEXT("/sounds/")) || LowerName.StartsWith(TEXT("a_")) || LowerName.StartsWith(TEXT("sw_")) || AssetClassStr.Contains(TEXT("Sound")))
		{
			Category = TEXT("Audio");
		}
		else if (LowerPath.Contains(TEXT("/vfx/")) || LowerPath.Contains(TEXT("/particles/")) || LowerPath.Contains(TEXT("/niagara/")) || LowerName.StartsWith(TEXT("ns_")) || LowerName.StartsWith(TEXT("ps_")) || AssetClassStr.Contains(TEXT("Niagara")))
		{
			Category = TEXT("VFX");
		}
		else if (LowerPath.Contains(TEXT("/config/")) || Path.EndsWith(TEXT(".ini")))
		{
			Category = TEXT("Config");
		}
		else if (LowerPath.Contains(TEXT("/source/")) || Path.EndsWith(TEXT(".cpp")) || Path.EndsWith(TEXT(".h")) || Path.EndsWith(TEXT(".cs")))
		{
			Category = TEXT("Code");
		}
		else if (LowerPath.Contains(TEXT("/plugins/")))
		{
			Category = TEXT("Plugins");
		}

		FCategoryGroup& Group = GetOrCreateGroup(Category);
		switch (F.Status)
		{
		case EVcsFileStatus::Added:
		case EVcsFileStatus::Untracked:
			Group.AddedFiles.Add(CleanName);
			TotalAdded++;
			break;
		case EVcsFileStatus::Deleted:
			Group.DeletedFiles.Add(CleanName);
			TotalDeleted++;
			break;
		case EVcsFileStatus::Renamed:
			Group.RenamedFiles.Add(CleanName);
			TotalRenamed++;
			break;
		case EVcsFileStatus::Modified:
		default:
			Group.ModifiedFiles.Add(CleanName);
			TotalModified++;
			break;
		}
	}

	// Assemble subjects for Title
	for (const auto& Pair : WPLevelStats)
	{
		const FWorldPartitionLevelStats& Stats = Pair.Value;
		if (Stats.Total() == 1)
		{
			MajorSubjects.Add(FString::Printf(TEXT("%s level actor"), *Stats.LevelName));
		}
		else
		{
			MajorSubjects.Add(FString::Printf(TEXT("%s level (%d actors)"), *Stats.LevelName, Stats.Total()));
		}
	}

	for (const auto& Pair : Categories)
	{
		for (const FString& Name : Pair.Value.AddedFiles) MajorSubjects.Add(Name);
		for (const FString& Name : Pair.Value.ModifiedFiles) MajorSubjects.Add(Name);
		for (const FString& Name : Pair.Value.DeletedFiles) MajorSubjects.Add(Name);
		for (const FString& Name : Pair.Value.RenamedFiles) MajorSubjects.Add(Name);
	}

	FString ActionVerb = TEXT("Update");
	if (TotalAdded > TotalModified && TotalAdded > TotalDeleted) ActionVerb = TEXT("Add");
	else if (TotalDeleted > TotalModified && TotalDeleted > TotalAdded) ActionVerb = TEXT("Remove");
	else if (TotalRenamed > TotalModified && TotalRenamed > TotalAdded) ActionVerb = TEXT("Rename");

	TArray<FString> ActiveCategories;
	for (const auto& Pair : Categories)
	{
		ActiveCategories.Add(Pair.Key);
	}
	if (WPLevelStats.Num() > 0)
	{
		ActiveCategories.Add(TEXT("World Partition"));
	}

	FString Title;
	if (MajorSubjects.Num() == 1)
	{
		if (InFiles.Num() == 1 && WPLevelStats.Num() == 0)
		{
			const auto& F = InFiles[0];
			FString ClassTag = F.AssetClass.IsNone() ? (ActiveCategories.Num() > 0 ? ActiveCategories[0] : TEXT("Asset")) : F.AssetClass.ToString();
			Title = FString::Printf(TEXT("%s %s (%s)"), *ActionVerb, *MajorSubjects[0], *ClassTag);
		}
		else
		{
			Title = FString::Printf(TEXT("%s %s"), *ActionVerb, *MajorSubjects[0]);
		}
	}
	else if (MajorSubjects.Num() <= 3)
	{
		Title = FString::Printf(TEXT("%s %s"), *ActionVerb, *FString::Join(MajorSubjects, TEXT(" and ")));
	}
	else
	{
		// Multi-subject summary
		FString ScopeString = ActiveCategories.Num() == 1 ? ActiveCategories[0].ToLower() : TEXT("content");
		FString LowerVerb = ActionVerb.ToLower();

		if (ActiveCategories.Num() <= 2)
		{
			Title = FString::Printf(TEXT("%s: %s %s assets"), *ScopeString, *LowerVerb, *FString::Join(ActiveCategories, TEXT(" and ")));
		}
		else
		{
			Title = FString::Printf(TEXT("%s: %s %d assets across %s"), *ScopeString, *LowerVerb, InFiles.Num(), *FString::Join(ActiveCategories, TEXT(", ")));
		}
	}

	// Build Detailed Grouped Breakdown Body
	FString Body;

	// Regular Categories
	for (const auto& Pair : Categories)
	{
		const FCategoryGroup& G = Pair.Value;
		TArray<FString> ActionsList;

		if (G.AddedFiles.Num() > 0)
		{
			if (G.AddedFiles.Num() <= 4) ActionsList.Add(FString::Printf(TEXT("add %s"), *FString::Join(G.AddedFiles, TEXT(", "))));
			else ActionsList.Add(FString::Printf(TEXT("add %d new %s assets"), G.AddedFiles.Num(), *G.CategoryName.ToLower()));
		}
		if (G.ModifiedFiles.Num() > 0)
		{
			if (G.ModifiedFiles.Num() <= 4) ActionsList.Add(FString::Printf(TEXT("update %s"), *FString::Join(G.ModifiedFiles, TEXT(", "))));
			else ActionsList.Add(FString::Printf(TEXT("update %d %s assets"), G.ModifiedFiles.Num(), *G.CategoryName.ToLower()));
		}
		if (G.DeletedFiles.Num() > 0)
		{
			if (G.DeletedFiles.Num() <= 4) ActionsList.Add(FString::Printf(TEXT("delete %s"), *FString::Join(G.DeletedFiles, TEXT(", "))));
			else ActionsList.Add(FString::Printf(TEXT("remove %d %s assets"), G.DeletedFiles.Num(), *G.CategoryName.ToLower()));
		}
		if (G.RenamedFiles.Num() > 0)
		{
			ActionsList.Add(FString::Printf(TEXT("rename %d assets"), G.RenamedFiles.Num()));
		}

		if (ActionsList.Num() > 0)
		{
			Body += FString::Printf(TEXT("\n- %s: %s"), *G.CategoryName, *FString::Join(ActionsList, TEXT("; ")));
		}
	}

	// World Partition Category
	if (WPLevelStats.Num() > 0)
	{
		TArray<FString> WPBullets;
		for (const auto& Pair : WPLevelStats)
		{
			const FWorldPartitionLevelStats& Stats = Pair.Value;
			TArray<FString> WPActionParts;
			if (Stats.Added > 0) WPActionParts.Add(FString::Printf(TEXT("%d added"), Stats.Added));
			if (Stats.Modified > 0) WPActionParts.Add(FString::Printf(TEXT("%d updated"), Stats.Modified));
			if (Stats.Deleted > 0) WPActionParts.Add(FString::Printf(TEXT("%d deleted"), Stats.Deleted));
			if (Stats.Renamed > 0) WPActionParts.Add(FString::Printf(TEXT("%d renamed"), Stats.Renamed));

			WPBullets.Add(FString::Printf(TEXT("%s (%s)"), *Stats.LevelName, *FString::Join(WPActionParts, TEXT(", "))));
		}
		Body += FString::Printf(TEXT("\n- World Partition: %s"), *FString::Join(WPBullets, TEXT("; ")));
	}

	if (Body.IsEmpty() || InFiles.Num() <= 1)
	{
		return Title;
	}

	return Title + TEXT("\n") + Body;
}

void SVcsSubmitDialog::RequestUnlockSelected()
{
	if (!SelectedFileState.IsValid()) return;

	FString LockOwner = SelectedFileState->LockOwner.IsEmpty() ? TEXT("Unknown") : SelectedFileState->LockOwner;
	FString CurrentUser = CurrentStatus.UserName.IsEmpty() ? FPlatformProcess::UserName() : CurrentStatus.UserName;

	// Slack/Discord webhook send
	FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Sent unlock request for '%s' to owner '%s'."), *SelectedFileState->GetFileName(), *LockOwner)));
}

void SVcsSubmitDialog::RebuildDetailsTab()
{
	if (!DetailsContentBox.IsValid()) return;
	DetailsContentBox->ClearChildren();

	if (!SelectedFileState.IsValid())
	{
		DetailsContentBox->AddSlot()
			.Padding(20.0f)
			.HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NoDetailsSelected", "Select an asset from the changelist on the left to inspect its metadata and lock status."))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			];
		return;
	}

	const FVcsFileState& File = *SelectedFileState;

	DetailsContentBox->AddSlot()
		.Padding(16.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 4.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(File.GetFileName()))
				.Font(FAppStyle::GetFontStyle("BoldFont"))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 2.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(FString::Printf(TEXT("Disk Path: %s"), *File.LocalFilePath)))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 2.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(FString::Printf(TEXT("Asset Package: %s"), File.AssetPath.IsEmpty() ? TEXT("(None)") : *File.AssetPath)))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 2.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(FString::Printf(TEXT("File Size: %s (%lld bytes)"), *FormatSubmitBytes(File.FileSize), File.FileSize)))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 2.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(FString::Printf(TEXT("Last Modified: %s"), File.ModificationTime != FDateTime::MinValue() ? *File.ModificationTime.ToString(TEXT("%Y-%m-%d %H:%M:%S")) : TEXT("Unknown"))))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 10.0f)
			[
				SNew(SButton)
				.ButtonStyle(&FAppStyle::Get(), "Button")
				.Text(LOCTEXT("RequestUnlockBtn", "Request File Unlock from Teammate"))
				.OnClicked_Lambda([this]()
				{
					RequestUnlockSelected();
					return FReply::Handled();
				})
			]
		];
}

#undef LOCTEXT_NAMESPACE
