// Copyright CyronicStudio. All Rights Reserved.

#include "UI/SVcsWorkspaceWidget.h"
#include "UI/SVcsSubmitDialog.h"
#include "UI/Widgets/SVcsChangelistTree.h"
#include "UI/Widgets/SVcsDiffViewer.h"
#include "UI/Widgets/SVcsHistoryView.h"
#include "UI/Widgets/SVcsShelveManager.h"
#include "UI/Widgets/SVcsMemoryLogView.h"
#include "UI/Widgets/SVcsBranchSelectorModal.h"
#include "Core/VcsProviderRegistry.h"
#include "Core/VcsSnapshotCache.h"
#include "Async/VcsTaskQueue.h"
#include "Async/VcsRemotePoller.h"
#include "Utils/VcsMergeHelper.h"
#include "Utils/VcsBlueprintRecompiler.h"
#include "Diff/VcsAssetDiffEngine.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Images/SImage.h"
#include "Styling/AppStyle.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "SVcsWorkspaceWidget"

namespace
{
	FString FormatWorkspaceBytes(int64 InBytes)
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

SVcsWorkspaceWidget::~SVcsWorkspaceWidget()
{
	if (ProgressHandle.IsValid())
	{
		FVcsTaskQueue::Get().OnTaskProgress.Remove(ProgressHandle);
		ProgressHandle.Reset();
	}
	if (CompletedHandle.IsValid())
	{
		FVcsTaskQueue::Get().OnTaskCompleted.Remove(CompletedHandle);
		CompletedHandle.Reset();
	}
	if (RemotePollerHandle.IsValid())
	{
		FVcsRemotePoller::Get().OnRemoteStatusUpdated.Remove(RemotePollerHandle);
		RemotePollerHandle.Reset();
	}
}

void SVcsWorkspaceWidget::Construct(const FArguments& InArgs)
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

	GroupingOptions = {
		MakeShared<FString>(TEXT("Tree (Folders)")),
		MakeShared<FString>(TEXT("List (Flat)")),
		MakeShared<FString>(TEXT("Asset Type")),
		MakeShared<FString>(TEXT("Status")),
		MakeShared<FString>(TEXT("Dependency Chain"))
	};

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(6.0f)
		[
			SNew(SVerticalBox)
			// 1. Header Toolbar
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				BuildHeaderToolbar()
			]
			// 2. 2-Panel Splitter: Left (Changelist) | Right (Tools)
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SSplitter)
				.Orientation(Orient_Horizontal)
				+ SSplitter::Slot()
				.Value(0.42f)
				[
					BuildLeftPanel()
				]
				+ SSplitter::Slot()
				.Value(0.58f)
				[
					BuildRightPanel()
				]
			]
		]
	];

	TWeakPtr<SVcsWorkspaceWidget> WeakSelf = SharedThis(this);
	RemotePollerHandle = FVcsRemotePoller::Get().OnRemoteStatusUpdated.AddLambda([WeakSelf](const FVcsStatus& NewStatus)
	{
		if (TSharedPtr<SVcsWorkspaceWidget> Strong = WeakSelf.Pin())
		{
			Strong->CurrentStatus = NewStatus;
		}
	});

	Refresh(true);
}

TSharedRef<SWidget> SVcsWorkspaceWidget::BuildHeaderToolbar()
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Brushes.Header"))
		.Padding(FMargin(8.0f, 5.0f))
		[
			SNew(SHorizontalBox)
			// Branch Selector Button
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonStyle(&FAppStyle::Get(), "Button")
				.ContentPadding(FMargin(8.0f, 3.0f))
				.ToolTipText(LOCTEXT("BranchSelectorTooltip", "Click to switch, create, or manage branches"))
				.OnClicked_Lambda([this]()
				{
					OpenBranchManager();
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
						.Image(FAppStyle::GetBrush("SourceControl.Branch"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([this]()
						{
							FString ProviderName = ActiveProvider.IsValid() ? ActiveProvider->GetProviderName().ToString() : TEXT("VCS");
							FString Branch = CurrentStatus.CurrentBranch.IsEmpty() ? TEXT("main") : CurrentStatus.CurrentBranch;
							return FText::FromString(FString::Printf(TEXT("%s: %s ▾"), *ProviderName, *Branch));
						})
						.Font(FAppStyle::GetFontStyle("NormalFontBold"))
					]
				]
			]
			// Ahead / Behind Summary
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
						return LOCTEXT("StatusUpToDate", "Up to date");
					}
					return FText::FromString(FString::Printf(TEXT("%d ahead, %d behind"), CurrentStatus.CommitsAhead, CurrentStatus.CommitsBehind));
				})
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Font(FAppStyle::GetFontStyle("SmallFont"))
			]
			// Conflict Alert Badge
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(6.0f, 0.0f)
			[
				SNew(SBorder)
				.Visibility_Lambda([this]() { return CurrentStatus.bHasConflicts ? EVisibility::Visible : EVisibility::Collapsed; })
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(0.85f, 0.15f, 0.15f, 1.0f))
				.Padding(FMargin(6.0f, 2.0f))
				[
					SNew(STextBlock)
					.Text(LOCTEXT("ConflictsDetectedBadge", "CONFLICTS DETECTED"))
					.Font(FAppStyle::GetFontStyle("SmallFontBold"))
					.ColorAndOpacity(FLinearColor::White)
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNullWidget::NullWidget
			]
			// Refresh
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(3.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(&FAppStyle::Get(), "Button")
				.Text(LOCTEXT("RefreshBtn", "Refresh"))
				.OnClicked_Lambda([this]()
				{
					Refresh(true);
					return FReply::Handled();
				})
			]
			// Sync / Pull
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(3.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(&FAppStyle::Get(), "Button")
				.Text(LOCTEXT("SyncBtn", "Sync / Pull"))
				.OnClicked_Lambda([this]()
				{
					if (ActiveProvider.IsValid())
					{
						FString Msg;
						ActiveProvider->Sync(Msg);
						Refresh(true);
					}
					return FReply::Handled();
				})
			]
			// Push
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(3.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(&FAppStyle::Get(), "Button")
				.Text(LOCTEXT("PushBtn", "Push"))
				.OnClicked_Lambda([this]()
				{
					if (ActiveProvider.IsValid())
					{
						FString Msg;
						ActiveProvider->Push(Msg);
						Refresh(true);
					}
					return FReply::Handled();
				})
			]
			// Commit / Submit Changes Button (Opens Dialog)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(6.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(&FAppStyle::Get(), "PrimaryButton")
				.ContentPadding(FMargin(12.0f, 3.0f))
				.Text(LOCTEXT("CommitChangesBtn", "Submit Changes..."))
				.OnClicked_Lambda([this]()
				{
					OpenSubmitWindow();
					return FReply::Handled();
				})
			]
		];
}

TSharedRef<SWidget> SVcsWorkspaceWidget::BuildLeftPanel()
{
	return SNew(SVerticalBox)
		// Toolbar (Filter + Grouping)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SAssignNew(FilterTextBox, SEditableTextBox)
				.HintText(LOCTEXT("FilterHint", "Search changelist..."))
				.OnTextChanged_Lambda([this](const FText& Text)
				{
					if (ChangelistTree.IsValid())
					{
						ChangelistTree->SetFilterText(Text);
					}
				})
			]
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
		// Selection Helpers: All, None, Invert, File Counts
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
				.Text(LOCTEXT("AllBtn", "All"))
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
				.Text(LOCTEXT("NoneBtn", "None"))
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
				.Text(LOCTEXT("InvertBtn", "Invert"))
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
					int64 Bytes = ChangelistTree.IsValid() ? ChangelistTree->GetTotalCheckedBytes() : 0;
					return FText::FromString(FString::Printf(TEXT("%d of %d checked (%s)"), Checked, Total, *FormatWorkspaceBytes(Bytes)));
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
			.OnFileSelected(this, &SVcsWorkspaceWidget::OnFileSelected)
			.OnRequestDiff(this, &SVcsWorkspaceWidget::OnRequestDiff)
			.OnRequestRevert(this, &SVcsWorkspaceWidget::OnRequestRevert)
			.OnResolveConflict(this, &SVcsWorkspaceWidget::OnResolveConflict)
			.OnLockUnlock(this, &SVcsWorkspaceWidget::OnLockUnlock)
			.OnRefreshRequested_Lambda([this]() { Refresh(true); })
		];
}

TSharedRef<SWidget> SVcsWorkspaceWidget::BuildRightPanel()
{
	SAssignNew(DiffViewer, SVcsDiffViewer);
	SAssignNew(HistoryView, SVcsHistoryView);
	SAssignNew(ShelveManager, SVcsShelveManager);
	SAssignNew(MemoryLogView, SVcsMemoryLogView);

	TSharedRef<SWidget> DetailsTabWidget = SNew(SScrollBox)
		+ SScrollBox::Slot()
		[
			SAssignNew(DetailsContentBox, SVerticalBox)
		];

	return SNew(SVerticalBox)
		// Tab Switcher Header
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
						return ActiveTab == EVcsWorkspaceTab::Diff ? FLinearColor(0.14f, 0.18f, 0.24f, 1.0f) : FLinearColor::Transparent;
					})
					.Padding(0.0f)
					[
						SNew(SButton)
						.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(10.0f, 4.0f))
						.OnClicked_Lambda([this]() { SetActiveTab(EVcsWorkspaceTab::Diff); return FReply::Handled(); })
						[
							SNew(STextBlock)
							.Text(LOCTEXT("TabDiff", "Diff Viewer"))
							.Font(FAppStyle::GetFontStyle("SmallFontBold"))
							.ColorAndOpacity_Lambda([this]() -> FSlateColor
							{
								return ActiveTab == EVcsWorkspaceTab::Diff ? FSlateColor(FLinearColor::White) : FSlateColor::UseSubduedForeground();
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
						return ActiveTab == EVcsWorkspaceTab::History ? FLinearColor(0.14f, 0.18f, 0.24f, 1.0f) : FLinearColor::Transparent;
					})
					.Padding(0.0f)
					[
						SNew(SButton)
						.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(10.0f, 4.0f))
						.OnClicked_Lambda([this]() { SetActiveTab(EVcsWorkspaceTab::History); return FReply::Handled(); })
						[
							SNew(STextBlock)
							.Text(LOCTEXT("TabHistory", "History & Revisions"))
							.Font(FAppStyle::GetFontStyle("SmallFontBold"))
							.ColorAndOpacity_Lambda([this]() -> FSlateColor
							{
								return ActiveTab == EVcsWorkspaceTab::History ? FSlateColor(FLinearColor::White) : FSlateColor::UseSubduedForeground();
							})
						]
					]
				]
				// Shelves Tab
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor_Lambda([this]()
					{
						return ActiveTab == EVcsWorkspaceTab::Shelves ? FLinearColor(0.14f, 0.18f, 0.24f, 1.0f) : FLinearColor::Transparent;
					})
					.Padding(0.0f)
					[
						SNew(SButton)
						.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(10.0f, 4.0f))
						.OnClicked_Lambda([this]() { SetActiveTab(EVcsWorkspaceTab::Shelves); return FReply::Handled(); })
						[
							SNew(STextBlock)
							.Text(LOCTEXT("TabShelves", "Shelves & Stashes"))
							.Font(FAppStyle::GetFontStyle("SmallFontBold"))
							.ColorAndOpacity_Lambda([this]() -> FSlateColor
							{
								return ActiveTab == EVcsWorkspaceTab::Shelves ? FSlateColor(FLinearColor::White) : FSlateColor::UseSubduedForeground();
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
						return ActiveTab == EVcsWorkspaceTab::MemoryLog ? FLinearColor(0.14f, 0.18f, 0.24f, 1.0f) : FLinearColor::Transparent;
					})
					.Padding(0.0f)
					[
						SNew(SButton)
						.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(10.0f, 4.0f))
						.OnClicked_Lambda([this]() { SetActiveTab(EVcsWorkspaceTab::MemoryLog); return FReply::Handled(); })
						[
							SNew(STextBlock)
							.Text(LOCTEXT("TabMemoryLog", "Memory Log"))
							.Font(FAppStyle::GetFontStyle("SmallFontBold"))
							.ColorAndOpacity_Lambda([this]() -> FSlateColor
							{
								return ActiveTab == EVcsWorkspaceTab::MemoryLog ? FSlateColor(FLinearColor::White) : FSlateColor::UseSubduedForeground();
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
						return ActiveTab == EVcsWorkspaceTab::Details ? FLinearColor(0.14f, 0.18f, 0.24f, 1.0f) : FLinearColor::Transparent;
					})
					.Padding(0.0f)
					[
						SNew(SButton)
						.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(10.0f, 4.0f))
						.OnClicked_Lambda([this]() { SetActiveTab(EVcsWorkspaceTab::Details); return FReply::Handled(); })
						[
							SNew(STextBlock)
							.Text(LOCTEXT("TabDetails", "Asset Details"))
							.Font(FAppStyle::GetFontStyle("SmallFontBold"))
							.ColorAndOpacity_Lambda([this]() -> FSlateColor
							{
								return ActiveTab == EVcsWorkspaceTab::Details ? FSlateColor(FLinearColor::White) : FSlateColor::UseSubduedForeground();
							})
						]
					]
				]
			]
		]
		// Tab Switcher Body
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
				ShelveManager.ToSharedRef()
			]
			+ SWidgetSwitcher::Slot()
			[
				MemoryLogView.ToSharedRef()
			]
			+ SWidgetSwitcher::Slot()
			[
				DetailsTabWidget
			]
		];
}

void SVcsWorkspaceWidget::SetActiveTab(EVcsWorkspaceTab Tab)
{
	ActiveTab = Tab;
	if (TabSwitcher.IsValid())
	{
		TabSwitcher->SetActiveWidgetIndex((int32)Tab);
	}

	if (Tab == EVcsWorkspaceTab::History && SelectedFileState.IsValid() && ActiveProvider.IsValid())
	{
		FString TargetFile = SelectedFileState->LocalFilePath;
		TSharedPtr<IVcsProvider> Provider = ActiveProvider;
		TWeakPtr<SVcsWorkspaceWidget> WeakSelf = SharedThis(this);

		FVcsTaskQueue::Get().EnqueueTask(
			LOCTEXT("LoadingHistory", "Loading revision history..."),
			[WeakSelf, Provider, TargetFile](TFunction<void(float, const FText&)> Progress)
			{
				if (!Provider.IsValid()) return false;
				TArray<FVcsHistoryEntry> Entries = Provider->GetHistory(TargetFile, 50);
				AsyncTask(ENamedThreads::GameThread, [WeakSelf, TargetFile, Entries, Provider]()
				{
					if (TSharedPtr<SVcsWorkspaceWidget> Strong = WeakSelf.Pin())
					{
						if (Strong->HistoryView.IsValid())
						{
							Strong->HistoryView->SetHistory(TargetFile, Entries, Provider);
						}
					}
				});
				return true;
			}
		);
	}
	else if (Tab == EVcsWorkspaceTab::Shelves && ShelveManager.IsValid())
	{
		ShelveManager->Refresh();
	}
	else if (Tab == EVcsWorkspaceTab::MemoryLog && MemoryLogView.IsValid())
	{
		MemoryLogView->Refresh();
	}
	else if (Tab == EVcsWorkspaceTab::Details)
	{
		RebuildDetailsTab();
	}
}

void SVcsWorkspaceWidget::Refresh(bool bForce)
{
	if (!ActiveProvider.IsValid()) return;

	if (ChangelistTree.IsValid())
	{
		ChangelistTree->SetLoading(true, LOCTEXT("ScanningWorkspace", "Scanning workspace changes..."));
	}

	TSharedPtr<IVcsProvider> Provider = ActiveProvider;
	TWeakPtr<SVcsWorkspaceWidget> WeakSelf = SharedThis(this);
	const uint64 RequestGeneration = FVcsSnapshotCache::Get().GetCurrentGeneration();

	FVcsSnapshotCache::Get().RequestRefresh(
		Provider,
		bForce,
		[WeakSelf, RequestGeneration](const FVcsRepositorySnapshot& Snapshot)
		{
			if (FVcsSnapshotCache::Get().GetCurrentGeneration() != RequestGeneration)
			{
				return;
			}
			if (TSharedPtr<SVcsWorkspaceWidget> Strong = WeakSelf.Pin())
			{
				Strong->CurrentStatus = Snapshot.Status;
				Strong->CurrentFiles = Snapshot.PendingFiles;
				if (Strong->ChangelistTree.IsValid())
				{
					Strong->ChangelistTree->SetFiles(Snapshot.PendingFiles);
				}
				if (Strong->MemoryLogView.IsValid())
				{
					Strong->MemoryLogView->Refresh();
				}
			}
		}
	);
}

void SVcsWorkspaceWidget::OnFileSelected(TSharedPtr<FVcsFileState> File)
{
	SelectedFileState = File;
	if (File.IsValid())
	{
		// Defer heavyweight .uasset/.umap visual diff until explicitly requested (double-click / Diff button)
		FString Ext = FPaths::GetExtension(File->LocalFilePath).ToLower();
		if (Ext != TEXT("uasset") && Ext != TEXT("umap"))
		{
			OnRequestDiff(File->LocalFilePath);
		}
	}
}

void SVcsWorkspaceWidget::OnRequestDiff(const FString& FilePath)
{
	if (!ActiveProvider.IsValid()) return;

	FString Ext = FPaths::GetExtension(FilePath).ToLower();
	if (Ext == TEXT("uasset") || Ext == TEXT("umap"))
	{
		FVcsAssetDiffEngine::LaunchVisualDiff(FilePath);
	}

	TSharedPtr<IVcsProvider> Provider = ActiveProvider;
	TWeakPtr<SVcsWorkspaceWidget> WeakSelf = SharedThis(this);

	FVcsTaskQueue::Get().EnqueueTask(
		LOCTEXT("GeneratingDiff", "Generating diff..."),
		[WeakSelf, Provider, FilePath](TFunction<void(float, const FText&)> Progress)
		{
			if (!Provider.IsValid()) return false;
			FVcsDiffResult Diff = Provider->GetDiff(FilePath);
			AsyncTask(ENamedThreads::GameThread, [WeakSelf, Diff]()
			{
				if (TSharedPtr<SVcsWorkspaceWidget> Strong = WeakSelf.Pin())
				{
					Strong->SetActiveTab(EVcsWorkspaceTab::Diff);
					if (Strong->DiffViewer.IsValid())
					{
						Strong->DiffViewer->SetDiff(Diff);
					}
				}
			});
			return true;
		}
	);
}

void SVcsWorkspaceWidget::OnRequestRevert(const TArray<FString>& FilePaths)
{
	if (FilePaths.Num() == 0 || !ActiveProvider.IsValid()) return;

	TWeakPtr<SVcsWorkspaceWidget> WeakSelf = SharedThis(this);
	SVcsSubmitDialog::ExecuteSafeRevert(ActiveProvider, FilePaths, [WeakSelf](bool bSuccess, bool bNeedsRefresh)
	{
		if (bNeedsRefresh)
		{
			if (TSharedPtr<SVcsWorkspaceWidget> StrongThis = WeakSelf.Pin())
			{
				StrongThis->Refresh(true);
			}
		}
	});
}

void SVcsWorkspaceWidget::OnResolveConflict(const FString& FilePath, uint8 Mode)
{
	if (!ActiveProvider.IsValid()) return;

	FString Error;
	bool bSuccess = false;
	if (Mode == 0)
	{
		bSuccess = FVcsMergeHelper::ResolveAcceptMine(ActiveProvider, FilePath, Error);
	}
	else if (Mode == 1)
	{
		bSuccess = FVcsMergeHelper::ResolveAcceptTheirs(ActiveProvider, FilePath, Error);
	}
	else if (Mode == 2)
	{
		bSuccess = FVcsMergeHelper::LaunchExternalMergeTool(FilePath, FilePath, FilePath, FilePath);
	}

	if (bSuccess)
	{
		Refresh(true);
	}
	else if (!Error.IsEmpty())
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Conflict resolution failed:\n%s"), *Error)));
	}
}

void SVcsWorkspaceWidget::OnLockUnlock(const TArray<FString>& FilePaths, bool bLock)
{
	if (!ActiveProvider.IsValid() || FilePaths.Num() == 0) return;

	FString Error;
	bool bSuccess = false;
	if (bLock)
	{
		bSuccess = ActiveProvider->Lock(FilePaths, Error);
	}
	else
	{
		bSuccess = ActiveProvider->Unlock(FilePaths, Error);
	}

	if (bSuccess)
	{
		Refresh(true);
	}
	else
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Lock operation failed:\n%s"), *Error)));
	}
}

void SVcsWorkspaceWidget::OpenBranchManager()
{
	TWeakPtr<SVcsWorkspaceWidget> WeakSelf = SharedThis(this);
	SVcsBranchSelectorModal::OpenModal(ActiveProvider, FSimpleDelegate::CreateLambda([WeakSelf]()
	{
		if (TSharedPtr<SVcsWorkspaceWidget> Strong = WeakSelf.Pin())
		{
			Strong->Refresh(true);
		}
	}));
}

void SVcsWorkspaceWidget::OpenSubmitWindow()
{
	SVcsSubmitDialog::OpenDialog(ActiveProvider);
}

void SVcsWorkspaceWidget::RebuildDetailsTab()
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
				.Text(LOCTEXT("NoDetailsSelected", "Select an asset from the changelist to inspect its properties."))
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
				.Text(FText::FromString(FString::Printf(TEXT("Status: %s"), *File.GetStatusText().ToString())))
				.ColorAndOpacity(File.GetStatusColor())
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
				.Text(FText::FromString(FString::Printf(TEXT("File Size: %s"), *FormatWorkspaceBytes(File.FileSize))))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 2.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(FString::Printf(TEXT("Lock Status: %s"), File.bIsLocked ? *FString::Printf(TEXT("Locked by %s"), *File.LockOwner) : TEXT("Unlocked"))))
				.ColorAndOpacity(File.bIsLocked ? FLinearColor(1.0f, 0.7f, 0.2f, 1.0f) : FSlateColor::UseSubduedForeground().GetSpecifiedColor())
			]
		];
}

#undef LOCTEXT_NAMESPACE
