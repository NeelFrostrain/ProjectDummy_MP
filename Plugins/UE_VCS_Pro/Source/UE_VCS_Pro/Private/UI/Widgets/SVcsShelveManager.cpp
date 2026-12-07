// Copyright CyronicStudio. All Rights Reserved.

#include "UI/Widgets/SVcsShelveManager.h"
#include "Core/VcsProviderRegistry.h"
#include "Async/VcsTaskQueue.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Images/SImage.h"
#include "Styling/AppStyle.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "SVcsShelveManager"

void SVcsShelveManager::Construct(const FArguments& InArgs)
{
	OnShelveRestored = InArgs._OnShelveRestored;

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(6.0f)
		[
			SNew(SVerticalBox)
			// Header Toolbar (Refresh, Apply, Pop, Drop)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("ShelvesHeader", "Shelved Changes / Stashes:"))
					.Font(FAppStyle::GetFontStyle("BoldFont"))
				]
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
					.ButtonStyle(&FAppStyle::Get(), "Button")
					.Text(LOCTEXT("RefreshShelvesBtn", "Refresh"))
					.OnClicked_Lambda([this]()
					{
						Refresh();
						return FReply::Handled();
					})
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonStyle(&FAppStyle::Get(), "Button")
					.Text(LOCTEXT("ApplyShelveBtn", "Apply Shelve"))
					.ToolTipText(LOCTEXT("ApplyShelveTooltip", "Apply stashed changes without removing from shelf"))
					.IsEnabled_Lambda([this]() { return SelectedShelve.IsValid(); })
					.OnClicked_Lambda([this]()
					{
						ApplySelectedShelve(false);
						return FReply::Handled();
					})
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonStyle(&FAppStyle::Get(), "PrimaryButton")
					.Text(LOCTEXT("PopShelveBtn", "Pop / Unshelve"))
					.ToolTipText(LOCTEXT("PopShelveTooltip", "Apply stashed changes and remove from shelf"))
					.IsEnabled_Lambda([this]() { return SelectedShelve.IsValid(); })
					.OnClicked_Lambda([this]()
					{
						ApplySelectedShelve(true);
						return FReply::Handled();
					})
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.ButtonStyle(&FAppStyle::Get(), "Button")
					.Text(LOCTEXT("DropShelveBtn", "Drop"))
					.ToolTipText(LOCTEXT("DropShelveTooltip", "Permanently delete this shelved changelist"))
					.IsEnabled_Lambda([this]() { return SelectedShelve.IsValid(); })
					.OnClicked_Lambda([this]()
					{
						DropSelectedShelve();
						return FReply::Handled();
					})
				]
			]
			// Splitter: Left (Shelves list) | Right (Files in shelf)
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SSplitter)
				.Orientation(Orient_Horizontal)
				+ SSplitter::Slot()
				.Value(0.55f)
				[
					SAssignNew(ShelveListView, SListView<TSharedPtr<FVcsShelveEntry>>)
					.ListItemsSource(&ShelveEntries)
					.OnGenerateRow(this, &SVcsShelveManager::OnGenerateRow)
					.OnSelectionChanged(this, &SVcsShelveManager::OnSelectionChanged)
					.SelectionMode(ESelectionMode::Single)
				]
				+ SSplitter::Slot()
				.Value(0.45f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
					.Padding(8.0f)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()
						[
							SAssignNew(FilesPreviewBox, SVerticalBox)
						]
					]
				]
			]
		]
	];

	Refresh();
}

void SVcsShelveManager::Refresh()
{
	ShelveEntries.Empty();
	SelectedShelve = nullptr;

	TSharedPtr<IVcsProvider> Provider = FVcsProviderRegistry::Get().GetActiveProvider();
	if (Provider.IsValid())
	{
		TArray<FVcsShelveEntry> RawShelves = Provider->GetShelvedChanges();
		for (const auto& S : RawShelves)
		{
			ShelveEntries.Add(MakeShared<FVcsShelveEntry>(S));
		}
	}

	if (ShelveListView.IsValid())
	{
		ShelveListView->RequestListRefresh();
	}

	RebuildFilesPreview();
}

TSharedRef<ITableRow> SVcsShelveManager::OnGenerateRow(TSharedPtr<FVcsShelveEntry> Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(STableRow<TSharedPtr<FVcsShelveEntry>>, OwnerTable)
		.Padding(FMargin(6.0f, 6.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 2.0f)
			[
				SNew(SHorizontalBox)
				// ID badge
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.2f, 0.5f, 0.8f, 0.8f))
					.Padding(FMargin(4.0f, 1.0f))
					[
						SNew(STextBlock)
						.Text(FText::FromString(Item->Id))
						.Font(FAppStyle::GetFontStyle("SmallFontBold"))
						.ColorAndOpacity(FLinearColor::White)
					]
				]
				// Originating branch badge (when available)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(6.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SBorder)
					.Visibility(Item->BranchName.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.18f, 0.42f, 0.25f, 0.85f))
					.Padding(FMargin(4.0f, 1.0f))
					[
						SNew(STextBlock)
						.Text(FText::FromString(Item->BranchName))
						.Font(FAppStyle::GetFontStyle("SmallFont"))
						.ColorAndOpacity(FLinearColor::White)
					]
				]
				// Date
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(Item->Date != FDateTime::MinValue() ? Item->Date.ToString(TEXT("%Y-%m-%d %H:%M")) : TEXT("")))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Font(FAppStyle::GetFontStyle("SmallFont"))
				]
			]
			// Description
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 2.0f, 0.0f, 2.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Item->Description))
				.Font(FAppStyle::GetFontStyle("BoldFont"))
				.AutoWrapText(true)
			]
			// Files Count
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(FText::FromString(FString::Printf(TEXT("%d file(s) stashed"), Item->Files.Num())))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Font(FAppStyle::GetFontStyle("SmallFont"))
			]
		];
}

void SVcsShelveManager::OnSelectionChanged(TSharedPtr<FVcsShelveEntry> SelectedItem, ESelectInfo::Type SelectInfo)
{
	SelectedShelve = SelectedItem;
	if (SelectedShelve.IsValid() && SelectedShelve->Files.Num() == 0)
	{
		TSharedPtr<IVcsProvider> Provider = FVcsProviderRegistry::Get().GetActiveProvider();
		if (Provider.IsValid())
		{
			SelectedShelve->Files = Provider->GetShelveFiles(SelectedShelve->Id);
		}
	}
	RebuildFilesPreview();
}

void SVcsShelveManager::RebuildFilesPreview()
{
	if (!FilesPreviewBox.IsValid()) return;
	FilesPreviewBox->ClearChildren();

	if (!SelectedShelve.IsValid())
	{
		FilesPreviewBox->AddSlot()
			.Padding(20.0f)
			.HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NoShelveSelected", "Select a shelved changelist on the left to preview its modified files."))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			];
		return;
	}

	FilesPreviewBox->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			SNew(STextBlock)
			.Text(FText::FromString(FString::Printf(TEXT("Files in %s (%d):"), *SelectedShelve->Id, SelectedShelve->Files.Num())))
			.Font(FAppStyle::GetFontStyle("BoldFont"))
		];

	for (const FString& File : SelectedShelve->Files)
	{
		FilesPreviewBox->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 2.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.File"))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(File))
					.Font(FAppStyle::GetFontStyle("SmallFont"))
				]
			];
	}
}

void SVcsShelveManager::ApplySelectedShelve(bool bPop)
{
	if (!SelectedShelve.IsValid()) return;

	TSharedPtr<IVcsProvider> Provider = FVcsProviderRegistry::Get().GetActiveProvider();
	if (!Provider.IsValid()) return;

	FString Error;
	bool bSuccess = false;
	if (bPop)
	{
		bSuccess = Provider->Unshelve(SelectedShelve->Id, Error);
	}
	else
	{
		bSuccess = Provider->ApplyShelve(SelectedShelve->Id, Error);
	}

	if (bSuccess)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Successfully applied %s to your working copy."), *SelectedShelve->Id)));
		OnShelveRestored.ExecuteIfBound();
		Refresh();
	}
	else
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Failed to apply shelve:\n%s"), *Error)));
	}
}

void SVcsShelveManager::DropSelectedShelve()
{
	if (!SelectedShelve.IsValid()) return;

	TSharedPtr<IVcsProvider> Provider = FVcsProviderRegistry::Get().GetActiveProvider();
	if (!Provider.IsValid()) return;

	EAppReturnType::Type Confirm = FMessageDialog::Open(
		EAppMsgType::YesNo,
		FText::FromString(FString::Printf(TEXT("Are you sure you want to drop / delete %s?"), *SelectedShelve->Id))
	);

	if (Confirm != EAppReturnType::Yes) return;

	FString Error;
	if (Provider->DropShelve(SelectedShelve->Id, Error))
	{
		Refresh();
	}
	else
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("Failed to drop shelve:\n%s"), *Error)));
	}
}

#undef LOCTEXT_NAMESPACE
