// Copyright CyronicStudio. All Rights Reserved.

#include "UI/Widgets/SVcsBranchSelectorModal.h"
#include "Async/VcsTaskQueue.h"
#include "Core/VcsMemoryLogger.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Images/SImage.h"
#include "Styling/AppStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/MessageDialog.h"

#define LOCTEXT_NAMESPACE "SVcsBranchSelectorModal"

void SVcsBranchSelectorModal::OpenModal(TSharedPtr<IVcsProvider> InProvider, FSimpleDelegate InOnBranchSwitched)
{
	if (!InProvider.IsValid()) return;

	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("BranchManagerTitle", "Branch Manager — Switch / Create Branch"))
		.ClientSize(FVector2D(460, 480))
		.SupportsMinimize(false)
		.SupportsMaximize(false);

	TSharedRef<SVcsBranchSelectorModal> Modal = SNew(SVcsBranchSelectorModal)
		.Provider(InProvider)
		.ParentWindow(Window)
		.OnBranchSwitched(InOnBranchSwitched);

	Window->SetContent(Modal);
	FSlateApplication::Get().AddModalWindow(Window, FSlateApplication::Get().GetActiveTopLevelWindow());
}

void SVcsBranchSelectorModal::Construct(const FArguments& InArgs)
{
	ActiveProvider = InArgs._Provider;
	ParentWindow = InArgs._ParentWindow;
	OnBranchSwitched = InArgs._OnBranchSwitched;

	if (ActiveProvider.IsValid())
	{
		TArray<FString> RawBranches = ActiveProvider->GetBranches(CurrentBranch);
		for (const FString& B : RawBranches)
		{
			AllBranches.Add(MakeShared<FString>(B));
		}
	}

	FilteredBranches = AllBranches;

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(12.0f)
		[
			SNew(SVerticalBox)
			// Header (Current Branch)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("CurrentBranchLabel", "Active Branch:"))
					.Font(FAppStyle::GetFontStyle("BoldFont"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(8.0f, 0.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.12f, 0.45f, 0.85f, 0.85f))
					.Padding(FMargin(6.0f, 2.0f))
					[
						SNew(STextBlock)
						.Text(FText::FromString(CurrentBranch.IsEmpty() ? TEXT("main") : CurrentBranch))
						.Font(FAppStyle::GetFontStyle("SmallFontBold"))
						.ColorAndOpacity(FLinearColor::White)
					]
				]
			]
			// Search Filter Box
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SAssignNew(FilterTextBox, SEditableTextBox)
				.HintText(LOCTEXT("SearchBranchesHint", "Filter branches..."))
				.OnTextChanged_Lambda([this](const FText& Query)
				{
					FString Filter = Query.ToString().TrimStartAndEnd().ToLower();
					FilteredBranches.Empty();
					for (const auto& B : AllBranches)
					{
						if (Filter.IsEmpty() || B->ToLower().Contains(Filter))
						{
							FilteredBranches.Add(B);
						}
					}
					if (BranchListView.IsValid())
					{
						BranchListView->RequestListRefresh();
					}
				})
			]
			// Branch List View
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			.Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SAssignNew(BranchListView, SListView<TSharedPtr<FString>>)
				.ListItemsSource(&FilteredBranches)
				.OnGenerateRow(this, &SVcsBranchSelectorModal::OnGenerateRow)
				.SelectionMode(ESelectionMode::Single)
				.OnMouseButtonDoubleClick_Lambda([this](TSharedPtr<FString> Item)
				{
					if (Item.IsValid())
					{
						SwitchToBranch(*Item);
					}
				})
			]
			// New Branch Creation Input
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SAssignNew(NewBranchTextBox, SEditableTextBox)
					.HintText(LOCTEXT("NewBranchHint", "New branch name (e.g. feature/inventory)..."))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.ButtonStyle(&FAppStyle::Get(), "Button")
					.Text(LOCTEXT("CreateBranchBtn", "Create Branch"))
					.OnClicked_Lambda([this]()
					{
						CreateNewBranch();
						return FReply::Handled();
					})
				]
			]
			// Actions Footer
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.ButtonStyle(&FAppStyle::Get(), "Button")
					.Text(LOCTEXT("DeleteBranchBtn", "Delete Selected"))
					.OnClicked_Lambda([this]()
					{
						DeleteSelectedBranch();
						return FReply::Handled();
					})
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNullWidget::NullWidget
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(6.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonStyle(&FAppStyle::Get(), "PrimaryButton")
					.Text(LOCTEXT("SwitchBranchBtn", "Switch Branch"))
					.OnClicked_Lambda([this]()
					{
						if (BranchListView.IsValid())
						{
							TArray<TSharedPtr<FString>> Selected = BranchListView->GetSelectedItems();
							if (Selected.Num() > 0 && Selected[0].IsValid())
							{
								SwitchToBranch(*Selected[0]);
							}
						}
						return FReply::Handled();
					})
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("CloseModalBtn", "Close"))
					.OnClicked_Lambda([this]()
					{
						if (ParentWindow.IsValid())
						{
							ParentWindow.Pin()->RequestDestroyWindow();
						}
						return FReply::Handled();
					})
				]
			]
		]
	];
}

TSharedRef<ITableRow> SVcsBranchSelectorModal::OnGenerateRow(TSharedPtr<FString> Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	bool bIsCurrent = Item.IsValid() && (*Item == CurrentBranch);

	return SNew(STableRow<TSharedPtr<FString>>, OwnerTable)
		.Padding(FMargin(6.0f, 4.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush("SourceControl.Branch"))
				.ColorAndOpacity(bIsCurrent ? FLinearColor(0.2f, 0.8f, 0.4f, 1.0f) : FSlateColor::UseForeground().GetSpecifiedColor())
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(FText::FromString(*Item))
				.Font(bIsCurrent ? FAppStyle::GetFontStyle("BoldFont") : FAppStyle::GetFontStyle("NormalFont"))
				.ColorAndOpacity(bIsCurrent ? FLinearColor(0.35f, 0.95f, 0.45f, 1.0f) : FSlateColor::UseForeground().GetSpecifiedColor())
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Visibility(bIsCurrent ? EVisibility::Visible : EVisibility::Collapsed)
				.Text(LOCTEXT("CurrentBadge", "(current)"))
				.Font(FAppStyle::GetFontStyle("SmallFont"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
		];
}

void SVcsBranchSelectorModal::SwitchToBranch(const FString& BranchName)
{
	if (!ActiveProvider.IsValid() || BranchName == CurrentBranch)
	{
		return;
	}

	FString Error;
	if (ActiveProvider->SwitchBranch(BranchName, Error))
	{
		OnBranchSwitched.ExecuteIfBound();
		if (ParentWindow.IsValid())
		{
			ParentWindow.Pin()->RequestDestroyWindow();
		}
	}
	else
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Failed to switch branch:\n%s"), *Error)));
	}
}

void SVcsBranchSelectorModal::CreateNewBranch()
{
	if (!NewBranchTextBox.IsValid() || !ActiveProvider.IsValid()) return;

	FString NewName = NewBranchTextBox->GetText().ToString().TrimStartAndEnd();
	if (NewName.IsEmpty())
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("EmptyBranchName", "Please enter a valid branch name."));
		return;
	}

	FString Error;
	if (ActiveProvider->CreateBranch(NewName, CurrentBranch, Error))
	{
		OnBranchSwitched.ExecuteIfBound();
		if (ParentWindow.IsValid())
		{
			ParentWindow.Pin()->RequestDestroyWindow();
		}
	}
	else
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Failed to create branch:\n%s"), *Error)));
	}
}

void SVcsBranchSelectorModal::DeleteSelectedBranch()
{
	if (!BranchListView.IsValid() || !ActiveProvider.IsValid()) return;

	TArray<TSharedPtr<FString>> Selected = BranchListView->GetSelectedItems();
	if (Selected.Num() == 0 || !Selected[0].IsValid()) return;

	FString BranchToDelete = *Selected[0];
	if (BranchToDelete == CurrentBranch)
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("CannotDeleteCurrentBranch", "Cannot delete the currently active branch."));
		return;
	}

	EAppReturnType::Type Confirm = FMessageDialog::Open(
		EAppMsgType::YesNo,
		FText::FromString(FString::Printf(TEXT("Are you sure you want to delete branch '%s'?"), *BranchToDelete))
	);

	if (Confirm == EAppReturnType::Yes)
	{
		FString Error;
		if (ActiveProvider->DeleteBranch(BranchToDelete, true, Error))
		{
			AllBranches.RemoveAll([BranchToDelete](const TSharedPtr<FString>& Item) { return *Item == BranchToDelete; });
			FilteredBranches.RemoveAll([BranchToDelete](const TSharedPtr<FString>& Item) { return *Item == BranchToDelete; });
			BranchListView->RequestListRefresh();
		}
		else
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Failed to delete branch:\n%s"), *Error)));
		}
	}
}

#undef LOCTEXT_NAMESPACE
