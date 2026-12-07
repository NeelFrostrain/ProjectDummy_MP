// Copyright CyronicStudio. All Rights Reserved.

#include "UI/Widgets/SVcsRepoHistoryView.h"
#include "UI/Widgets/SVcsDiffViewer.h"
#include "Diff/VcsAssetDiffEngine.h"
#include "Async/VcsTaskQueue.h"
#include "Async/Async.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Styling/AppStyle.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "SVcsRepoHistoryView"

namespace RepoHistoryUiHelpers
{
	static FLinearColor GetStatusColor(EVcsFileStatus Status)
	{
		switch (Status)
		{
		case EVcsFileStatus::Added:   return FLinearColor(0.2f, 0.8f, 0.3f, 1.0f);
		case EVcsFileStatus::Deleted: return FLinearColor(0.9f, 0.3f, 0.3f, 1.0f);
		case EVcsFileStatus::Renamed: return FLinearColor(0.9f, 0.6f, 0.2f, 1.0f);
		default:                      return FLinearColor(0.2f, 0.6f, 1.0f, 1.0f);
		}
	}

	static FString GetStatusShortLabel(EVcsFileStatus Status)
	{
		switch (Status)
		{
		case EVcsFileStatus::Added:   return TEXT("A");
		case EVcsFileStatus::Deleted: return TEXT("D");
		case EVcsFileStatus::Renamed: return TEXT("R");
		default:                      return TEXT("M");
		}
	}
}

void SVcsRepoHistoryView::Construct(const FArguments& InArgs)
{
	ActiveProvider = InArgs._Provider;
	RefOptions.Add(MakeShared<FString>(TEXT("HEAD (Current)")));

	ChildSlot
	[
		SNew(SVerticalBox)
		// Top Toolbar: Ref Scope + Search + Refresh
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 6.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("ScopeLabel", "Branch / Tag:"))
				.Font(FAppStyle::GetFontStyle("SmallFontBold"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SAssignNew(RefComboBox, SComboBox<TSharedPtr<FString>>)
				.OptionsSource(&RefOptions)
				.OnGenerateWidget_Lambda([](TSharedPtr<FString> Opt)
				{
					return SNew(STextBlock).Text(FText::FromString(*Opt)).Margin(FMargin(4.0f, 2.0f));
				})
				.OnSelectionChanged_Lambda([this](TSharedPtr<FString> Opt, ESelectInfo::Type SelectInfo)
				{
					if (Opt.IsValid() && SelectInfo != ESelectInfo::Direct)
					{
						FString NewRef = (*Opt == TEXT("HEAD (Current)")) ? FString() : *Opt;
						SetTargetRef(NewRef);
					}
				})
				[
					SNew(STextBlock)
					.Text_Lambda([this]()
					{
						return FText::FromString(SelectedRefName.IsEmpty() ? TEXT("HEAD (Current)") : SelectedRefName);
					})
					.Margin(FMargin(4.0f, 2.0f))
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SAssignNew(SearchTextBox, SEditableTextBox)
				.HintText(LOCTEXT("SearchHistoryHint", "Search commits by message, author, or SHA (Enter to search)..."))
				.OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type CommitType)
				{
					if (CommitType == ETextCommit::OnEnter)
					{
						SearchQuery = Text.ToString().TrimStartAndEnd();
						LoadHistoryPage(true);
					}
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("SearchBtn", "Search"))
				.OnClicked_Lambda([this]()
				{
					SearchQuery = SearchTextBox.IsValid() ? SearchTextBox->GetText().ToString().TrimStartAndEnd() : FString();
					LoadHistoryPage(true);
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("RefreshHistoryBtn", "Refresh"))
				.OnClicked_Lambda([this]()
				{
					Refresh();
					return FReply::Handled();
				})
			]
		]
		// Main Splitter: Commit List (Left) | Commit Details + Changed Files + Diff (Right)
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SSplitter)
			.Orientation(Orient_Horizontal)
			+ SSplitter::Slot()
			.Value(0.45f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
				.Padding(4.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					[
						SAssignNew(CommitListView, SListView<TSharedPtr<FVcsCommitDetails>>)
						.ListItemsSource(&Commits)
						.OnGenerateRow(this, &SVcsRepoHistoryView::OnGenerateCommitRow)
						.OnSelectionChanged(this, &SVcsRepoHistoryView::OnCommitSelected)
						.SelectionMode(ESelectionMode::Single)
					]
					// Footer state (Loading / Error / Empty / Load More / End of history)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(4.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text_Lambda([this]()
							{
								if (bIsLoadingPage) return LOCTEXT("LoadingCommits", "Loading commits...");
								if (!HistoryError.IsEmpty()) return FText::FromString(HistoryError);
								if (bIsEmptyRepo) return LOCTEXT("EmptyRepo", "Repository has no commits yet.");
								if (Commits.Num() == 0) return LOCTEXT("NoCommitsMatch", "No commits match the current filter.");
								if (!bHasMore) return FText::FromString(FString::Printf(TEXT("End of history (%d commits loaded)"), Commits.Num()));
								return FText::FromString(FString::Printf(TEXT("%d commits loaded"), Commits.Num()));
							})
							.ColorAndOpacity_Lambda([this]()
							{
								return HistoryError.IsEmpty() ? FSlateColor::UseSubduedForeground() : FSlateColor(FLinearColor(0.95f, 0.35f, 0.35f, 1.0f));
							})
							.Font(FAppStyle::GetFontStyle("SmallFont"))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SButton)
							.Visibility_Lambda([this]() { return (bHasMore && !bIsLoadingPage) ? EVisibility::Visible : EVisibility::Collapsed; })
							.Text(LOCTEXT("LoadMoreBtn", "Load More"))
							.OnClicked_Lambda([this]()
							{
								LoadHistoryPage(false);
								return FReply::Handled();
							})
						]
					]
				]
			]
			+ SSplitter::Slot()
			.Value(0.55f)
			[
				SNew(SSplitter)
				.Orientation(Orient_Vertical)
				+ SSplitter::Slot()
				.Value(0.45f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
					.Padding(6.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SAssignNew(CommitDetailHeaderBox, SVerticalBox)
						]
						+ SVerticalBox::Slot()
						.FillHeight(1.0f)
						.Padding(0.0f, 6.0f, 0.0f, 0.0f)
						[
							SAssignNew(ChangedFilesListView, SListView<TSharedPtr<FVcsCommitChangedFile>>)
							.ListItemsSource(&ChangedFiles)
							.OnGenerateRow(this, &SVcsRepoHistoryView::OnGenerateChangedFileRow)
							.OnSelectionChanged(this, &SVcsRepoHistoryView::OnChangedFileSelected)
							.SelectionMode(ESelectionMode::Single)
						]
					]
				]
				+ SSplitter::Slot()
				.Value(0.55f)
				[
					SAssignNew(InlineDiffViewer, SVcsDiffViewer)
				]
			]
		]
	];

	RebuildCommitDetailHeader();
	if (ActiveProvider.IsValid())
	{
		Refresh();
	}
}

void SVcsRepoHistoryView::SetProvider(TSharedPtr<IVcsProvider> InProvider)
{
	ActiveProvider = InProvider;
	SelectedRefName.Empty();
	SearchQuery.Empty();
	if (SearchTextBox.IsValid())
	{
		SearchTextBox->SetText(FText::GetEmpty());
	}
	Refresh();
}

void SVcsRepoHistoryView::SetTargetRef(const FString& InRefName)
{
	SelectedRefName = InRefName;
	LoadHistoryPage(true);
}

void SVcsRepoHistoryView::Refresh()
{
	RefreshRefsAsync();
	LoadHistoryPage(true);
}

void SVcsRepoHistoryView::RefreshRefsAsync()
{
	TSharedPtr<IVcsProvider> Provider = ActiveProvider;
	if (!Provider.IsValid()) return;

	TWeakPtr<SVcsRepoHistoryView> WeakSelf = SharedThis(this);
	const uint64 Gen = HistoryGeneration;

	FVcsTaskQueue::Get().EnqueueTask(
		LOCTEXT("LoadingRefsTask", "Loading branches and tags..."),
		[WeakSelf, Provider, Gen](TFunction<void(float, const FText&)>)
		{
			FVcsRefListResult Refs = Provider->GetRefs();
			AsyncTask(ENamedThreads::GameThread, [WeakSelf, Refs, Gen]()
			{
				TSharedPtr<SVcsRepoHistoryView> Strong = WeakSelf.Pin();
				if (!Strong.IsValid() || Strong->HistoryGeneration != Gen)
				{
					return;
				}

				Strong->RefOptions.Reset();
				Strong->RefOptions.Add(MakeShared<FString>(TEXT("HEAD (Current)")));
				if (Refs.bSuccess)
				{
					for (const FVcsRefEntry& Entry : Refs.Refs)
					{
						Strong->RefOptions.Add(MakeShared<FString>(Entry.Name));
					}
				}
				if (Strong->RefComboBox.IsValid())
				{
					Strong->RefComboBox->RefreshOptions();
				}
			});
			return true;
		}
	);
}

void SVcsRepoHistoryView::LoadHistoryPage(bool bReset)
{
	if (!ActiveProvider.IsValid()) return;

	if (bReset)
	{
		++HistoryGeneration;
		Commits.Reset();
		SelectedCommit.Reset();
		SelectedCommitDetails.Reset();
		ChangedFiles.Reset();
		bHasMore = false;
		bIsEmptyRepo = false;
		HistoryError.Empty();
		DetailError.Empty();
		if (CommitListView.IsValid()) CommitListView->RequestListRefresh();
		if (ChangedFilesListView.IsValid()) ChangedFilesListView->RequestListRefresh();
		if (InlineDiffViewer.IsValid()) InlineDiffViewer->Clear();
		RebuildCommitDetailHeader();
	}

	bIsLoadingPage = true;
	const uint64 RequestGen = HistoryGeneration;
	FVcsRepoHistoryQuery Query;
	Query.RefName = SelectedRefName;
	Query.SearchQuery = SearchQuery;
	Query.Skip = Commits.Num();
	Query.MaxCount = PageSize;

	TSharedPtr<IVcsProvider> Provider = ActiveProvider;
	TWeakPtr<SVcsRepoHistoryView> WeakSelf = SharedThis(this);

	FVcsTaskQueue::Get().EnqueueTask(
		LOCTEXT("LoadingRepoHistoryTask", "Loading commit history..."),
		[WeakSelf, Provider, Query, RequestGen](TFunction<void(float, const FText&)>)
		{
			FVcsRepoHistoryPage Page = Provider->GetRepositoryHistory(Query);
			AsyncTask(ENamedThreads::GameThread, [WeakSelf, Page, RequestGen]()
			{
				TSharedPtr<SVcsRepoHistoryView> Strong = WeakSelf.Pin();
				if (!Strong.IsValid() || Strong->HistoryGeneration != RequestGen)
				{
					// Discard stale background result
					return;
				}

				Strong->bIsLoadingPage = false;
				if (!Page.bSuccess)
				{
					Strong->HistoryError = Page.ErrorMessage;
					Strong->bHasMore = false;
					return;
				}

				Strong->bIsEmptyRepo = Page.bIsEmptyRepo;
				Strong->bHasMore = Page.bHasMore;
				for (const FVcsCommitDetails& C : Page.Commits)
				{
					Strong->Commits.Add(MakeShared<FVcsCommitDetails>(C));
				}

				if (Strong->CommitListView.IsValid())
				{
					Strong->CommitListView->RequestListRefresh();
				}
			});
			return Page.bSuccess;
		}
	);
}

TSharedRef<ITableRow> SVcsRepoHistoryView::OnGenerateCommitRow(TSharedPtr<FVcsCommitDetails> Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	TSharedRef<SHorizontalBox> TopLine = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.22f, 0.45f, 0.78f, 0.9f))
			.Padding(FMargin(5.0f, 1.0f))
			[
				SNew(STextBlock)
				.Text(FText::FromString(Item->ShortRevisionId))
				.Font(FAppStyle::GetFontStyle("SmallFontBold"))
				.ColorAndOpacity(FLinearColor::White)
			]
		];

	for (const FString& RefLabel : Item->RefLabels)
	{
		const bool bIsTag = RefLabel.StartsWith(TEXT("tag:"));
		TopLine->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(bIsTag ? FLinearColor(0.65f, 0.45f, 0.12f, 0.9f) : FLinearColor(0.18f, 0.55f, 0.28f, 0.9f))
				.Padding(FMargin(4.0f, 1.0f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(RefLabel))
					.Font(FAppStyle::GetFontStyle("SmallFont"))
					.ColorAndOpacity(FLinearColor::White)
				]
			];
	}

	TopLine->AddSlot()
		.FillWidth(1.0f)
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(FText::FromString(Item->Date != FDateTime::MinValue() ? Item->Date.ToString(TEXT("%Y-%m-%d %H:%M")) : TEXT("")))
			.Font(FAppStyle::GetFontStyle("SmallFont"))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		];

	return SNew(STableRow<TSharedPtr<FVcsCommitDetails>>, OwnerTable)
		.Padding(FMargin(6.0f, 4.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				TopLine
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 3.0f, 0.0f, 1.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Item->Subject))
				.Font(FAppStyle::GetFontStyle("BoldFont"))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(FText::FromString(Item->Author))
				.Font(FAppStyle::GetFontStyle("SmallFont"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
		];
}

void SVcsRepoHistoryView::OnCommitSelected(TSharedPtr<FVcsCommitDetails> Item, ESelectInfo::Type SelectInfo)
{
	SelectedCommit = Item;
	SelectedCommitDetails.Reset();
	ChangedFiles.Reset();
	DetailError.Empty();
	if (ChangedFilesListView.IsValid()) ChangedFilesListView->RequestListRefresh();
	if (InlineDiffViewer.IsValid()) InlineDiffViewer->Clear();

	if (!Item.IsValid() || !ActiveProvider.IsValid())
	{
		RebuildCommitDetailHeader();
		return;
	}

	++DetailGeneration;
	bIsLoadingDetails = true;
	RebuildCommitDetailHeader();

	const uint64 RequestGen = DetailGeneration;
	const FString RevisionId = Item->RevisionId;
	TSharedPtr<IVcsProvider> Provider = ActiveProvider;
	TWeakPtr<SVcsRepoHistoryView> WeakSelf = SharedThis(this);

	FVcsTaskQueue::Get().EnqueueTask(
		LOCTEXT("LoadingCommitDetailsTask", "Loading commit details..."),
		[WeakSelf, Provider, RevisionId, RequestGen](TFunction<void(float, const FText&)>)
		{
			FVcsCommitDetails Details;
			const bool bOk = Provider->GetCommitDetails(RevisionId, Details);

			AsyncTask(ENamedThreads::GameThread, [WeakSelf, Details, bOk, RequestGen]()
			{
				TSharedPtr<SVcsRepoHistoryView> Strong = WeakSelf.Pin();
				if (!Strong.IsValid() || Strong->DetailGeneration != RequestGen)
				{
					return;
				}

				Strong->bIsLoadingDetails = false;
				if (!bOk)
				{
					Strong->DetailError = Details.ErrorMessage;
					Strong->RebuildCommitDetailHeader();
					return;
				}

				Strong->SelectedCommitDetails = MakeShared<FVcsCommitDetails>(Details);
				for (const FVcsCommitChangedFile& F : Details.ChangedFiles)
				{
					Strong->ChangedFiles.Add(MakeShared<FVcsCommitChangedFile>(F));
				}
				if (Strong->ChangedFilesListView.IsValid())
				{
					Strong->ChangedFilesListView->RequestListRefresh();
				}
				Strong->RebuildCommitDetailHeader();
			});
			return bOk;
		}
	);
}

void SVcsRepoHistoryView::RebuildCommitDetailHeader()
{
	if (!CommitDetailHeaderBox.IsValid()) return;
	CommitDetailHeaderBox->ClearChildren();

	TSharedPtr<FVcsCommitDetails> Info = SelectedCommitDetails.IsValid() ? SelectedCommitDetails : SelectedCommit;
	if (!Info.IsValid())
	{
		CommitDetailHeaderBox->AddSlot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("SelectCommitPrompt", "Select a commit on the left to inspect its full message, SHA, and changed files."))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			];
		return;
	}

	FString ParentInfo = TEXT("Initial commit (no parent)");
	if (Info->ParentIds.Num() == 1)
	{
		ParentInfo = FString::Printf(TEXT("Parent: %s"), *Info->ParentIds[0].Left(8));
	}
	else if (Info->ParentIds.Num() > 1)
	{
		ParentInfo = FString::Printf(TEXT("Merge commit (%d parents, comparing vs %s)"), Info->ParentIds.Num(), *Info->ParentIds[0].Left(8));
	}

	CommitDetailHeaderBox->AddSlot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(FText::FromString(FString::Printf(TEXT("SHA: %s  |  %s"), *Info->RevisionId, *ParentInfo)))
				.Font(FAppStyle::GetFontStyle("SmallFontBold"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("CopyShaBtn", "Copy SHA"))
				.OnClicked_Lambda([Rev = Info->RevisionId]()
				{
					FPlatformApplicationMisc::ClipboardCopy(*Rev);
					return FReply::Handled();
				})
			]
		];

	CommitDetailHeaderBox->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 4.0f)
		[
			SNew(SBox)
			.MaxDesiredHeight(90.0f)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					SNew(STextBlock)
					.Text(FText::FromString(Info->FullMessage.IsEmpty() ? Info->Subject : Info->FullMessage))
					.AutoWrapText(true)
				]
			]
		];

	if (bIsLoadingDetails)
	{
		CommitDetailHeaderBox->AddSlot().AutoHeight()[ SNew(STextBlock).Text(LOCTEXT("LoadingFiles", "Loading changed files...")).ColorAndOpacity(FSlateColor::UseSubduedForeground()) ];
	}
	else if (!DetailError.IsEmpty())
	{
		CommitDetailHeaderBox->AddSlot().AutoHeight()[ SNew(STextBlock).Text(FText::FromString(DetailError)).ColorAndOpacity(FLinearColor(0.95f, 0.35f, 0.35f, 1.0f)) ];
	}
}

TSharedRef<ITableRow> SVcsRepoHistoryView::OnGenerateChangedFileRow(TSharedPtr<FVcsCommitChangedFile> Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	const FString DisplayPath = (!Item->OldRelativeFilePath.IsEmpty() && Item->Status == EVcsFileStatus::Renamed)
		? FString::Printf(TEXT("%s -> %s"), *Item->OldRelativeFilePath, *Item->RelativeFilePath)
		: Item->RelativeFilePath;

	const FString Ext = FPaths::GetExtension(Item->RelativeFilePath).ToLower();
	const bool bIsUAsset = (Ext == TEXT("uasset") || Ext == TEXT("umap"));

	return SNew(STableRow<TSharedPtr<FVcsCommitChangedFile>>, OwnerTable)
		.Padding(FMargin(4.0f, 2.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(RepoHistoryUiHelpers::GetStatusColor(Item->Status))
				.Padding(FMargin(4.0f, 1.0f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(RepoHistoryUiHelpers::GetStatusShortLabel(Item->Status)))
					.Font(FAppStyle::GetFontStyle("SmallFontBold"))
					.ColorAndOpacity(FLinearColor::White)
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(FText::FromString(DisplayPath))
				.Font(FAppStyle::GetFontStyle("SmallFont"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(4.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton)
				.Visibility(bIsUAsset ? EVisibility::Visible : EVisibility::Collapsed)
				.Text(LOCTEXT("VisualDiffBtn", "Visual Diff"))
				.OnClicked_Lambda([this, Item]()
				{
					if (Item.IsValid())
					{
						OpenDiffForFile(*Item, true);
					}
					return FReply::Handled();
				})
			]
		];
}

void SVcsRepoHistoryView::OnChangedFileSelected(TSharedPtr<FVcsCommitChangedFile> FileItem, ESelectInfo::Type SelectInfo)
{
	if (FileItem.IsValid())
	{
		OpenDiffForFile(*FileItem, false);
	}
}

void SVcsRepoHistoryView::OpenDiffForFile(const FVcsCommitChangedFile& FileItem, bool bForceVisual)
{
	if (!ActiveProvider.IsValid() || !SelectedCommitDetails.IsValid())
	{
		return;
	}

	const FString RevId = SelectedCommitDetails->RevisionId;
	const FString ParentId = SelectedCommitDetails->ParentIds.Num() > 0 ? SelectedCommitDetails->ParentIds[0] : FString();

	if (bForceVisual)
	{
		FString VisualErr;
		if (!FVcsAssetDiffEngine::LaunchVisualDiffBetweenRevisions(FileItem.RelativeFilePath, ParentId, RevId, VisualErr, FileItem.OldRelativeFilePath))
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(VisualErr));
		}
		return;
	}

	const uint64 RequestGen = DetailGeneration;
	TSharedPtr<IVcsProvider> Provider = ActiveProvider;
	TWeakPtr<SVcsRepoHistoryView> WeakSelf = SharedThis(this);
	const FString FilePath = FileItem.RelativeFilePath;
	const FString OldPath = FileItem.OldRelativeFilePath;

	FVcsTaskQueue::Get().EnqueueTask(
		LOCTEXT("LoadingHistoricalDiffTask", "Loading historical file diff..."),
		[WeakSelf, Provider, RevId, FilePath, ParentId, OldPath, RequestGen](TFunction<void(float, const FText&)>)
		{
			FVcsDiffResult Diff = Provider->GetFileDiffInRevision(RevId, FilePath, ParentId, OldPath);
			AsyncTask(ENamedThreads::GameThread, [WeakSelf, Diff, RequestGen]()
			{
				TSharedPtr<SVcsRepoHistoryView> Strong = WeakSelf.Pin();
				if (!Strong.IsValid() || Strong->DetailGeneration != RequestGen)
				{
					return;
				}
				if (Strong->InlineDiffViewer.IsValid())
				{
					Strong->InlineDiffViewer->SetDiff(Diff);
				}
			});
			return Diff.bSuccess;
		}
	);
}

#undef LOCTEXT_NAMESPACE
