// Copyright CyronicStudio. All Rights Reserved.

#include "UI/Widgets/SVcsBranchesTagsView.h"
#include "Async/VcsTaskQueue.h"
#include "Async/Async.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Styling/AppStyle.h"
#include "Misc/MessageDialog.h"

#define LOCTEXT_NAMESPACE "SVcsBranchesTagsView"

void SVcsBranchesTagsView::Construct(const FArguments& InArgs)
{
	ActiveProvider = InArgs._Provider;
	OnViewHistoryRequested = InArgs._OnViewHistoryRequested;
	OnBranchChanged = InArgs._OnBranchChanged;

	ChildSlot
	[
		SNew(SVerticalBox)
		// Status + Detached HEAD banner + Filter
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 6.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(SBorder)
				.Visibility_Lambda([this]() { return bIsDetachedHead ? EVisibility::Visible : EVisibility::Collapsed; })
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(0.85f, 0.45f, 0.12f, 0.95f))
				.Padding(FMargin(6.0f, 2.0f))
				[
					SNew(STextBlock)
					.Text_Lambda([this]() { return FText::FromString(CurrentBranchDisplay.IsEmpty() ? TEXT("Detached HEAD") : CurrentBranchDisplay); })
					.Font(FAppStyle::GetFontStyle("SmallFontBold"))
					.ColorAndOpacity(FLinearColor::White)
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SAssignNew(FilterTextBox, SEditableTextBox)
				.HintText(LOCTEXT("FilterRefsHint", "Filter local branches, remote branches, and tags..."))
				.OnTextChanged_Lambda([this](const FText& Text)
				{
					FilterText = Text.ToString().TrimStartAndEnd().ToLower();
					ApplyFilter();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("RefreshRefsBtn", "Refresh"))
				.OnClicked_Lambda([this]()
				{
					Refresh();
					return FReply::Handled();
				})
			]
		]
		// Create New Branch bar
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 6.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SAssignNew(NewBranchTextBox, SEditableTextBox)
				.HintText(LOCTEXT("NewBranchHint", "New branch name..."))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("CreateBranchBtn", "Create & Checkout"))
				.OnClicked_Lambda([this]()
				{
					CreateBranch();
					return FReply::Handled();
				})
			]
		]
		// Refs list
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
			.Padding(4.0f)
			[
				SAssignNew(RefListView, SListView<TSharedPtr<FVcsRefEntry>>)
				.ListItemsSource(&FilteredRefs)
				.OnGenerateRow(this, &SVcsBranchesTagsView::OnGenerateRow)
				.SelectionMode(ESelectionMode::Single)
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(2.0f, 4.0f, 2.0f, 0.0f)
		[
			SNew(STextBlock)
			.Text_Lambda([this]()
			{
				if (!LoadError.IsEmpty()) return FText::FromString(LoadError);
				if (AllRefs.Num() == 0) return LOCTEXT("NoRefsFound", "No branches or tags found.");
				return FText::FromString(FString::Printf(TEXT("Showing %d of %d refs"), FilteredRefs.Num(), AllRefs.Num()));
			})
			.Font(FAppStyle::GetFontStyle("SmallFont"))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		]
	];

	if (ActiveProvider.IsValid())
	{
		Refresh();
	}
}

void SVcsBranchesTagsView::SetProvider(TSharedPtr<IVcsProvider> InProvider)
{
	ActiveProvider = InProvider;
	Refresh();
}

void SVcsBranchesTagsView::Refresh()
{
	if (!ActiveProvider.IsValid()) return;

	++LoadGeneration;
	const uint64 Gen = LoadGeneration;
	TSharedPtr<IVcsProvider> Provider = ActiveProvider;
	TWeakPtr<SVcsBranchesTagsView> WeakSelf = SharedThis(this);

	FVcsTaskQueue::Get().EnqueueTask(
		LOCTEXT("LoadingRefsListTask", "Loading branches and tags..."),
		[WeakSelf, Provider, Gen](TFunction<void(float, const FText&)>)
		{
			FVcsRefListResult Result = Provider->GetRefs();
			AsyncTask(ENamedThreads::GameThread, [WeakSelf, Result, Gen]()
			{
				TSharedPtr<SVcsBranchesTagsView> Strong = WeakSelf.Pin();
				if (!Strong.IsValid() || Strong->LoadGeneration != Gen)
				{
					return;
				}

				Strong->AllRefs.Reset();
				Strong->bIsDetachedHead = Result.bIsDetachedHead;
				Strong->CurrentBranchDisplay = Result.CurrentBranch;
				Strong->LoadError = Result.bSuccess ? FString() : Result.ErrorMessage;

				if (Result.bSuccess)
				{
					for (const FVcsRefEntry& E : Result.Refs)
					{
						Strong->AllRefs.Add(MakeShared<FVcsRefEntry>(E));
					}
				}
				Strong->ApplyFilter();
			});
			return Result.bSuccess;
		}
	);
}

void SVcsBranchesTagsView::ApplyFilter()
{
	FilteredRefs.Reset();
	for (const TSharedPtr<FVcsRefEntry>& Entry : AllRefs)
	{
		if (FilterText.IsEmpty() || Entry->Name.ToLower().Contains(FilterText) || Entry->Subject.ToLower().Contains(FilterText))
		{
			FilteredRefs.Add(Entry);
		}
	}
	if (RefListView.IsValid())
	{
		RefListView->RequestListRefresh();
	}
}

TSharedRef<ITableRow> SVcsBranchesTagsView::OnGenerateRow(TSharedPtr<FVcsRefEntry> Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	const bool bIsLocal = (Item->RefType == EVcsRefType::LocalBranch);
	const bool bIsRemote = (Item->RefType == EVcsRefType::RemoteBranch);
	const bool bIsTag = (Item->RefType == EVcsRefType::Tag);

	FString BadgeText = bIsTag ? TEXT("Release Tag") : (bIsRemote ? TEXT("Remote") : (Item->bIsCurrentBranch ? TEXT("Current Branch") : TEXT("Local")));
	FLinearColor BadgeColor = Item->bIsCurrentBranch
		? FLinearColor(0.16f, 0.62f, 0.28f, 0.95f)
		: (bIsTag ? FLinearColor(0.68f, 0.45f, 0.12f, 0.95f) : (bIsRemote ? FLinearColor(0.35f, 0.38f, 0.55f, 0.9f) : FLinearColor(0.22f, 0.45f, 0.72f, 0.85f)));

	FString TrackingText;
	if (bIsLocal && Item->bHasUpstream && (Item->CommitsAhead > 0 || Item->CommitsBehind > 0))
	{
		TrackingText = FString::Printf(TEXT("+%d / -%d vs %s"), Item->CommitsAhead, Item->CommitsBehind, *Item->UpstreamName);
	}
	else if (bIsLocal && Item->bHasUpstream)
	{
		TrackingText = FString::Printf(TEXT("tracks %s"), *Item->UpstreamName);
	}

	return SNew(STableRow<TSharedPtr<FVcsRefEntry>>, OwnerTable)
		.Padding(FMargin(6.0f, 4.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(BadgeColor)
				.Padding(FMargin(5.0f, 1.0f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(BadgeText))
					.Font(FAppStyle::GetFontStyle("SmallFontBold"))
					.ColorAndOpacity(FLinearColor::White)
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(FText::FromString(FString::Printf(TEXT("%s  (%s)"), *Item->Name, *Item->ShortCommitId)))
					.Font(Item->bIsCurrentBranch ? FAppStyle::GetFontStyle("BoldFont") : FAppStyle::GetFontStyle("NormalFont"))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(FText::FromString(TrackingText.IsEmpty() ? Item->Subject : FString::Printf(TEXT("%s  |  %s"), *TrackingText, *Item->Subject)))
					.Font(FAppStyle::GetFontStyle("SmallFont"))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("ViewHistoryBtn", "View History"))
				.OnClicked_Lambda([this, Name = Item->Name]()
				{
					OnViewHistoryRequested.ExecuteIfBound(Name);
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(SButton)
				.Visibility((!bIsTag && !Item->bIsCurrentBranch) ? EVisibility::Visible : EVisibility::Collapsed)
				.Text(LOCTEXT("CheckoutBtn", "Checkout"))
				.OnClicked_Lambda([this, Name = Item->Name]()
				{
					CheckoutBranch(Name);
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SButton)
				.Visibility((bIsLocal && !Item->bIsCurrentBranch) ? EVisibility::Visible : EVisibility::Collapsed)
				.Text(LOCTEXT("DeleteBtn", "Delete"))
				.OnClicked_Lambda([this, Name = Item->Name]()
				{
					DeleteBranch(Name);
					return FReply::Handled();
				})
			]
		];
}

void SVcsBranchesTagsView::CreateBranch()
{
	if (!ActiveProvider.IsValid() || !NewBranchTextBox.IsValid()) return;
	const FString Name = NewBranchTextBox->GetText().ToString().TrimStartAndEnd();
	if (Name.IsEmpty()) return;

	FString Error;
	if (ActiveProvider->CreateBranch(Name, FString(), Error))
	{
		NewBranchTextBox->SetText(FText::GetEmpty());
		Refresh();
		OnBranchChanged.ExecuteIfBound();
	}
	else
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Failed to create branch:\n%s"), *Error)));
	}
}

void SVcsBranchesTagsView::CheckoutBranch(const FString& BranchName)
{
	if (!ActiveProvider.IsValid()) return;
	FString Error;
	if (ActiveProvider->SwitchBranch(BranchName, Error))
	{
		Refresh();
		OnBranchChanged.ExecuteIfBound();
	}
	else
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Failed to checkout branch:\n%s"), *Error)));
	}
}

void SVcsBranchesTagsView::DeleteBranch(const FString& BranchName)
{
	if (!ActiveProvider.IsValid()) return;
	EAppReturnType::Type Confirm = FMessageDialog::Open(
		EAppMsgType::YesNo,
		FText::FromString(FString::Printf(TEXT("Delete local branch '%s'?"), *BranchName))
	);
	if (Confirm != EAppReturnType::Yes) return;

	FString Error;
	if (ActiveProvider->DeleteBranch(BranchName, false, Error))
	{
		Refresh();
	}
	else
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Failed to delete branch:\n%s"), *Error)));
	}
}

#undef LOCTEXT_NAMESPACE
