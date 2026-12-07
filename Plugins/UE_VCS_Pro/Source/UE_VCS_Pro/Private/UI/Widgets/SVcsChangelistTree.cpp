// Copyright CyronicStudio. All Rights Reserved.

#include "UI/Widgets/SVcsChangelistTree.h"
#include "UI/UEVCSProStyle.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "Diff/VcsAssetDiffEngine.h"

#define LOCTEXT_NAMESPACE "SVcsChangelistTree"

namespace
{
	FString FormatTreeFileSize(int64 InBytes)
	{
		if (InBytes < 1024)
		{
			return FString::Printf(TEXT("%lld B"), InBytes);
		}
		else if (InBytes < 1024 * 1024)
		{
			return FString::Printf(TEXT("%.1f KB"), (float)InBytes / 1024.0f);
		}
		else
		{
			return FString::Printf(TEXT("%.1f MB"), (float)InBytes / (1024.0f * 1024.0f));
		}
	}
}

bool FVcsChangelistTreeItem::IsChecked() const
{
	if (!bIsGroup)
	{
		return FileState.IsValid() && FileState->bIsSelected;
	}

	for (const auto& Child : Children)
	{
		if (Child->IsChecked())
		{
			return true;
		}
	}
	return false;
}

void FVcsChangelistTreeItem::SetChecked(bool bChecked)
{
	if (!bIsGroup)
	{
		if (FileState.IsValid())
		{
			FileState->bIsSelected = bChecked;
		}
	}
	else
	{
		for (auto& Child : Children)
		{
			Child->SetChecked(bChecked);
		}
	}
}

void FVcsChangelistTreeItem::ToggleChecked()
{
	if (!bIsGroup)
	{
		if (FileState.IsValid())
		{
			FileState->bIsSelected = !FileState->bIsSelected;
		}
	}
	else
	{
		bool bTarget = (GetCheckBoxState() != ECheckBoxState::Checked);
		SetChecked(bTarget);
	}
}

int32 FVcsChangelistTreeItem::GetTotalFileCount() const
{
	if (!bIsGroup) return 1;
	int32 Total = 0;
	for (const auto& Child : Children)
	{
		if (Child.IsValid())
		{
			Total += Child->GetTotalFileCount();
		}
	}
	return Total;
}

ECheckBoxState FVcsChangelistTreeItem::GetCheckBoxState() const
{
	if (!bIsGroup)
	{
		return (FileState.IsValid() && FileState->bIsSelected) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
	}

	int32 CheckedCount = 0;
	int32 TotalLeaves = 0;

	TFunction<void(const FVcsChangelistTreeItem*)> CountLeaves = [&](const FVcsChangelistTreeItem* Node)
	{
		if (!Node->bIsGroup)
		{
			TotalLeaves++;
			if (Node->FileState.IsValid() && Node->FileState->bIsSelected)
			{
				CheckedCount++;
			}
		}
		else
		{
			for (const auto& Child : Node->Children)
			{
				if (Child.IsValid()) CountLeaves(Child.Get());
			}
		}
	};

	CountLeaves(this);

	if (CheckedCount == 0) return ECheckBoxState::Unchecked;
	if (CheckedCount == TotalLeaves) return ECheckBoxState::Checked;
	return ECheckBoxState::Undetermined;
}

class SVcsChangelistTreeRow : public STableRow<TSharedPtr<FVcsChangelistTreeItem>>
{
public:
	SLATE_BEGIN_ARGS(SVcsChangelistTreeRow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTable, TSharedPtr<FVcsChangelistTreeItem> InItem)
	{
		Item = InItem;

		TSharedPtr<SWidget> RowContent;

		if (Item->bIsGroup)
		{
			const FSlateBrush* GroupIcon = FAppStyle::GetBrush("Icons.FolderClosed");
			if (Item->GroupMode == EVcsGroupingMode::Status && Item->GroupStatus != EVcsFileStatus::Unknown)
			{
				GroupIcon = FUEVCSProStyle::GetStatusIconBrush(Item->GroupStatus);
			}
			else if (Item->GroupMode == EVcsGroupingMode::DependencyChain)
			{
				GroupIcon = FAppStyle::GetBrush("Icons.Hierarchy");
			}

			RowContent = SNew(SHorizontalBox)
				// Checkbox
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(2.0f, 0.0f)
				[
					SNew(SCheckBox)
					.IsChecked_Lambda([this]() { return Item.IsValid() ? Item->GetCheckBoxState() : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
					{
						if (Item.IsValid())
						{
							Item->SetChecked(NewState == ECheckBoxState::Checked);
						}
					})
				]
				// Group Icon
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f)
				[
					SNew(SImage)
					.Image(GroupIcon)
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
				// Group Title
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(Item->DisplayName))
					.Font(FAppStyle::GetFontStyle("BoldFont"))
				]
				// Count Pill Badge (Total files in this sub-tree)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(6.0f, 0.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.20f, 0.20f, 0.24f, 0.8f))
					.Padding(FMargin(5.0f, 1.0f))
					[
						SNew(STextBlock)
						.Text(FText::FromString(FString::Printf(TEXT("%d"), Item->GetTotalFileCount())))
						.Font(FAppStyle::GetFontStyle("SmallFontBold"))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
				];
		}
		else
		{
			const FVcsFileState& State = *Item->FileState;
			FLinearColor StatusCol = FUEVCSProStyle::GetStatusColor(State.Status);
			FLinearColor StatusBgCol = FUEVCSProStyle::GetStatusBgColor(State.Status);
			const FSlateBrush* StatusIcon = FUEVCSProStyle::GetStatusIconBrush(State.Status);
			bool bIsConflicted = (State.Status == EVcsFileStatus::Conflicted);
			bool bIsLocked = !State.LockOwner.IsEmpty();

			// Accent line color on the far left
			FLinearColor LeftBarCol = FLinearColor::Transparent;
			if (bIsConflicted)
			{
				LeftBarCol = FLinearColor(1.0f, 0.20f, 0.20f, 1.0f);
			}
			else if (bIsLocked)
			{
				LeftBarCol = FLinearColor(1.0f, 0.78f, 0.18f, 1.0f);
			}
			else if (State.Status == EVcsFileStatus::Added)
			{
				LeftBarCol = FLinearColor(0.20f, 0.78f, 0.35f, 0.8f);
			}
			else if (State.Status == EVcsFileStatus::Modified)
			{
				LeftBarCol = FLinearColor(0.96f, 0.65f, 0.15f, 0.8f);
			}

			RowContent = SNew(SHorizontalBox)
				// Left Edge Accent Bar
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SBox)
					.WidthOverride(3.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
						.BorderBackgroundColor(LeftBarCol)
					]
				]
				// Checkbox
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(2.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SCheckBox)
					.IsChecked_Lambda([this]() { return Item.IsValid() ? Item->GetCheckBoxState() : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
					{
						if (Item.IsValid())
						{
							Item->SetChecked(NewState == ECheckBoxState::Checked);
						}
					})
				]
				// Two-line Content: Top (Status + Class + Alerts + Name + Size), Bottom (Location Path)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				.Padding(2.0f, 2.0f)
				[
					SNew(SVerticalBox)
					// Top Line
					+ SVerticalBox::Slot()
					.AutoHeight()
					.VAlign(VAlign_Center)
					[
						SNew(SHorizontalBox)
						// Status Badge (Compact Acronym Tag)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.0f, 0.0f, 4.0f, 0.0f)
						[
							SNew(SBorder)
							.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
							.BorderBackgroundColor(StatusBgCol)
							.Padding(FMargin(4.0f, 1.0f))
							.ToolTipText(FUEVCSProStyle::GetStatusDescription(State.Status))
							[
								SNew(STextBlock)
								.Text(FUEVCSProStyle::GetStatusShortCode(State.Status))
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
								.ColorAndOpacity(StatusCol)
							]
						]
						// Asset Class Pill Badge (Compact)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.0f, 0.0f, 4.0f, 0.0f)
						[
							SNew(SBorder)
							.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
							.BorderBackgroundColor(FLinearColor(0.18f, 0.18f, 0.22f, 0.75f))
							.Padding(FMargin(4.0f, 1.0f))
							[
								SNew(STextBlock)
								.Text(FText::FromName(State.AssetClass.IsNone() ? FName("File") : State.AssetClass))
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
								.ColorAndOpacity(FLinearColor(0.75f, 0.78f, 0.84f, 1.0f))
							]
						]
						// Conflict Warning Alert
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.0f, 0.0f, 4.0f, 0.0f)
						[
							SNew(SBorder)
							.Visibility(bIsConflicted ? EVisibility::Visible : EVisibility::Collapsed)
							.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
							.BorderBackgroundColor(FLinearColor(0.85f, 0.15f, 0.15f, 1.0f))
							.Padding(FMargin(5.0f, 2.0f))
							.ToolTipText(LOCTEXT("ConflictRowTooltip", "Conflict detected! Right-click this asset to resolve or launch external 3-way merge."))
							[
								SNew(STextBlock)
								.Text(LOCTEXT("ConflictAlertTag", "⚠ CONFLICT"))
								.Font(FAppStyle::GetFontStyle("SmallFontBold"))
								.ColorAndOpacity(FLinearColor::White)
							]
						]
						// Lock Owner Warning Alert
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.0f, 0.0f, 4.0f, 0.0f)
						[
							SNew(SBorder)
							.Visibility(bIsLocked ? EVisibility::Visible : EVisibility::Collapsed)
							.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
							.BorderBackgroundColor(FLinearColor(0.70f, 0.50f, 0.05f, 1.0f))
							.Padding(FMargin(5.0f, 2.0f))
							.ToolTipText(FText::FromString(FString::Printf(TEXT("Locked exclusively by %s"), *State.LockOwner)))
							[
								SNew(STextBlock)
								.Text(FText::FromString(FString::Printf(TEXT("🔒 %s"), *State.LockOwner)))
								.Font(FAppStyle::GetFontStyle("SmallFontBold"))
								.ColorAndOpacity(FLinearColor::White)
							]
						]
						// File Name
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						.Padding(2.0f, 0.0f)
						[
							SNew(STextBlock)
							.Text(FText::FromString(Item->DisplayName))
							.Font(FAppStyle::GetFontStyle(bIsConflicted ? "BoldFont" : "NormalFont"))
							.ColorAndOpacity(bIsConflicted ? FLinearColor(1.0f, 0.4f, 0.4f, 1.0f) : FSlateColor::UseForeground())
						]
						// File Size
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(6.0f, 0.0f, 0.0f, 0.0f)
						[
							SNew(STextBlock)
							.Text(FText::FromString(FormatTreeFileSize(State.FileSize)))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
						]
					]
					// Bottom Line: Directory Path Location
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 1.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Visibility(State.GetDirectoryPath().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
						.Text(FText::FromString(State.GetDirectoryPath()))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
					]
				];
		}

		STableRow<TSharedPtr<FVcsChangelistTreeItem>>::Construct(
			STableRow<TSharedPtr<FVcsChangelistTreeItem>>::FArguments()
			.Content()
			[
				RowContent.ToSharedRef()
			],
			InOwnerTable
		);
	}

private:
	TSharedPtr<FVcsChangelistTreeItem> Item;
};

void SVcsChangelistTree::Construct(const FArguments& InArgs)
{
	OnFileSelected = InArgs._OnFileSelected;
	OnSelectionChanged = InArgs._OnSelectionChanged;
	OnRequestDiff = InArgs._OnRequestDiff;
	OnRequestRevert = InArgs._OnRequestRevert;
	OnResolveConflict = InArgs._OnResolveConflict;
	OnLockUnlock = InArgs._OnLockUnlock;
	OnRefreshRequested = InArgs._OnRefreshRequested;

	ChildSlot
	[
		SAssignNew(StateSwitcher, SWidgetSwitcher)
		.WidgetIndex(0)
		// Index 0: Normal Tree View
		+ SWidgetSwitcher::Slot()
		[
			SAssignNew(TreeView, STreeView<TSharedPtr<FVcsChangelistTreeItem>>)
			.TreeItemsSource(&RootItems)
			.OnGenerateRow(this, &SVcsChangelistTree::OnGenerateRow)
			.OnGetChildren(this, &SVcsChangelistTree::OnGetChildren)
			.OnSelectionChanged(this, &SVcsChangelistTree::OnTreeSelectionChanged)
			.OnContextMenuOpening(this, &SVcsChangelistTree::OnContextMenuOpening)
			.SelectionMode(ESelectionMode::Multi)
		]
		// Index 1: Loading State
		+ SWidgetSwitcher::Slot()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.Padding(20.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 10.0f)
				[
					SNew(SThrobber)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("ScanningTitle", "Scanning Repository Changes..."))
					.Font(FAppStyle::GetFontStyle("BoldFont"))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				[
					SAssignNew(LoadingTextBlock, STextBlock)
					.Text(LOCTEXT("ScanningSubtitle", "Querying provider working copy and branch status..."))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			]
		]
		// Index 2: Clean State (No Changes)
		+ SWidgetSwitcher::Slot()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.Padding(24.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("WorkingCopyClean", "Working Copy Clean"))
					.Font(FAppStyle::GetFontStyle("BoldFont"))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 12.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("NoChangesDetected", "No uncommitted modifications, additions, or deletions found in this project."))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				[
					SNew(SButton)
					.ButtonStyle(&FAppStyle::Get(), "Button")
					.Text(LOCTEXT("RefreshWorkspaceBtn", "Refresh Repository"))
					.OnClicked_Lambda([this]()
					{
						OnRefreshRequested.ExecuteIfBound();
						return FReply::Handled();
					})
				]
			]
		]
		// Index 3: Error State
		+ SWidgetSwitcher::Slot()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.Padding(24.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 12.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.Warning"))
					.ColorAndOpacity(FLinearColor(1.0f, 0.3f, 0.3f, 1.0f))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("VcsProviderErrorTitle", "VCS Provider Error"))
					.Font(FAppStyle::GetFontStyle("BoldFont"))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 12.0f)
				[
					SAssignNew(ErrorTextBlock, STextBlock)
					.Text(LOCTEXT("DefaultVcsError", "Unable to detect a working version control repository. Please check your project settings."))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				[
					SNew(SButton)
					.ButtonStyle(&FAppStyle::Get(), "PrimaryButton")
					.Text(LOCTEXT("RetryConnectionBtn", "Retry Connection"))
					.OnClicked_Lambda([this]()
					{
						ClearError();
						OnRefreshRequested.ExecuteIfBound();
						return FReply::Handled();
					})
				]
			]
		]
	];
}

void SVcsChangelistTree::SetFiles(const TArray<FVcsFileState>& InFiles)
{
	bIsLoading = false;
	bHasError = false;

	// Preserve checked state across refreshes
	TMap<FString, bool> PrevCheckedByPath;
	for (const TSharedPtr<FVcsFileState>& Existing : AllFileStates)
	{
		if (Existing.IsValid() && !Existing->RelativeFilePath.IsEmpty())
		{
			PrevCheckedByPath.Add(Existing->RelativeFilePath, Existing->bIsSelected);
		}
	}

	AllFileStates.Empty();
	for (const FVcsFileState& File : InFiles)
	{
		TSharedPtr<FVcsFileState> NewState = MakeShared<FVcsFileState>(File);
		if (const bool* PrevChecked = PrevCheckedByPath.Find(NewState->RelativeFilePath))
		{
			NewState->bIsSelected = *PrevChecked;
		}
		AllFileStates.Add(NewState);
	}
	RebuildTree();
	UpdateStateSwitcher();
}

void SVcsChangelistTree::SetGroupingMode(EVcsGroupingMode InMode)
{
	if (GroupingMode != InMode)
	{
		GroupingMode = InMode;
		RebuildTree();
	}
}

void SVcsChangelistTree::SetFilterText(const FText& InFilter)
{
	FilterText = InFilter;
	RebuildTree();
}

void SVcsChangelistTree::SetAllChecked(bool bChecked)
{
	for (auto& Item : RootItems)
	{
		Item->SetChecked(bChecked);
	}
}

void SVcsChangelistTree::InvertSelection()
{
	for (auto& Item : RootItems)
	{
		Item->ToggleChecked();
	}
}

TArray<FVcsFileState> SVcsChangelistTree::GetCheckedFiles() const
{
	TArray<FVcsFileState> Result;
	for (const auto& State : AllFileStates)
	{
		if (State.IsValid() && State->bIsSelected)
		{
			Result.Add(*State);
		}
	}
	return Result;
}

int64 SVcsChangelistTree::GetTotalCheckedBytes() const
{
	int64 TotalBytes = 0;
	for (const auto& State : AllFileStates)
	{
		if (State.IsValid() && State->bIsSelected)
		{
			TotalBytes += State->FileSize;
		}
	}
	return TotalBytes;
}

void SVcsChangelistTree::SetLoading(bool bInLoading, const FText& InStatus)
{
	bIsLoading = bInLoading;
	LoadingStatusText = InStatus;
	if (LoadingTextBlock.IsValid() && !InStatus.IsEmpty())
	{
		LoadingTextBlock->SetText(InStatus);
	}
	UpdateStateSwitcher();
}

void SVcsChangelistTree::SetError(const FText& InError)
{
	bHasError = true;
	ErrorMessage = InError;
	if (ErrorTextBlock.IsValid())
	{
		ErrorTextBlock->SetText(InError);
	}
	UpdateStateSwitcher();
}

void SVcsChangelistTree::ClearError()
{
	bHasError = false;
	UpdateStateSwitcher();
}

void SVcsChangelistTree::UpdateStateSwitcher()
{
	if (!StateSwitcher.IsValid()) return;

	if (bHasError)
	{
		StateSwitcher->SetActiveWidgetIndex(3);
	}
	else if (bIsLoading)
	{
		StateSwitcher->SetActiveWidgetIndex(1);
	}
	else if (AllFileStates.Num() == 0)
	{
		StateSwitcher->SetActiveWidgetIndex(2);
	}
	else
	{
		StateSwitcher->SetActiveWidgetIndex(0);
	}
}

void SVcsChangelistTree::SelectRelatedDependencies(const FString& AssetPackageName)
{
	if (AssetPackageName.IsEmpty())
	{
		return;
	}

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	TArray<FName> Dependencies;
	AssetRegistry.GetDependencies(*AssetPackageName, Dependencies);

	for (const FName& DepPackage : Dependencies)
	{
		FString DepStr = DepPackage.ToString();
		for (auto& File : AllFileStates)
		{
			if (File.IsValid() && File->AssetPath == DepStr)
			{
				File->bIsSelected = true;
			}
		}
	}
}

void SVcsChangelistTree::RebuildTree()
{
	// Capture current selection & collapsed groups before rebuilding
	TSet<FString> PrevSelectedPaths;
	TSet<FString> PrevCollapsedGroups;
	if (TreeView.IsValid())
	{
		for (const TSharedPtr<FVcsChangelistTreeItem>& Sel : TreeView->GetSelectedItems())
		{
			if (Sel.IsValid() && !Sel->bIsGroup && Sel->FileState.IsValid())
			{
				PrevSelectedPaths.Add(Sel->FileState->RelativeFilePath);
			}
		}

		TFunction<void(TSharedPtr<FVcsChangelistTreeItem>)> CaptureCollapsed = [&](TSharedPtr<FVcsChangelistTreeItem> Node)
		{
			if (Node.IsValid() && Node->bIsGroup)
			{
				if (!TreeView->IsItemExpanded(Node))
				{
					PrevCollapsedGroups.Add(Node->DisplayName);
				}
				for (const auto& Child : Node->Children)
				{
					CaptureCollapsed(Child);
				}
			}
		};
		for (const auto& Item : RootItems)
		{
			CaptureCollapsed(Item);
		}
	}

	RootItems.Empty();
	FString FilterString = FilterText.ToString().TrimStartAndEnd().ToLower();

	TArray<TSharedPtr<FVcsFileState>> FilteredFiles;
	for (const auto& State : AllFileStates)
	{
		if (!State.IsValid()) continue;

		if (!FilterString.IsEmpty())
		{
			bool bMatches = State->GetFileName().ToLower().Contains(FilterString)
				|| State->RelativeFilePath.ToLower().Contains(FilterString)
				|| State->AssetClass.ToString().ToLower().Contains(FilterString)
				|| State->GetStatusText().ToString().ToLower().Contains(FilterString);

			if (!bMatches) continue;
		}

		FilteredFiles.Add(State);
	}

	if (GroupingMode == EVcsGroupingMode::Flat)
	{
		// 1. List Mode: Clean flat list of files
		for (const auto& State : FilteredFiles)
		{
			RootItems.Add(MakeShared<FVcsChangelistTreeItem>(State));
		}
	}
	else if (GroupingMode == EVcsGroupingMode::Folder)
	{
		// 2. Tree Mode: True nested hierarchical directory tree
		TMap<FString, TSharedPtr<FVcsChangelistTreeItem>> PathToNode;

		auto GetOrCreateFolderNode = [&](const FString& InFullPath, auto& SelfRef) -> TSharedPtr<FVcsChangelistTreeItem>
		{
			if (InFullPath.IsEmpty()) return nullptr;

			if (TSharedPtr<FVcsChangelistTreeItem>* Found = PathToNode.Find(InFullPath))
			{
				return *Found;
			}

			// Split path into parent directory and current folder name
			FString ParentPath;
			FString FolderName;
			if (!InFullPath.Split(TEXT("/"), &ParentPath, &FolderName, ESearchCase::IgnoreCase, ESearchDir::FromEnd))
			{
				FolderName = InFullPath;
				ParentPath = TEXT("");
			}

			TSharedPtr<FVcsChangelistTreeItem> ParentNode = nullptr;
			if (!ParentPath.IsEmpty())
			{
				ParentNode = SelfRef(ParentPath, SelfRef);
			}

			TSharedPtr<FVcsChangelistTreeItem> NewFolderItem = MakeShared<FVcsChangelistTreeItem>(FolderName, true, EVcsGroupingMode::Folder);
			PathToNode.Add(InFullPath, NewFolderItem);

			if (ParentNode.IsValid())
			{
				NewFolderItem->Parent = ParentNode;
				ParentNode->Children.Add(NewFolderItem);
			}
			else
			{
				RootItems.Add(NewFolderItem);
			}

			return NewFolderItem;
		};

		for (const auto& State : FilteredFiles)
		{
			FString RelativeDir = State->GetDirectoryPath();
			RelativeDir.ReplaceInline(TEXT("\\"), TEXT("/"));
			while (RelativeDir.StartsWith(TEXT("/"))) RelativeDir.RightChopInline(1);
			while (RelativeDir.EndsWith(TEXT("/"))) RelativeDir.LeftChopInline(1);

			TSharedPtr<FVcsChangelistTreeItem> ParentFolder = nullptr;
			if (!RelativeDir.IsEmpty())
			{
				ParentFolder = GetOrCreateFolderNode(RelativeDir, GetOrCreateFolderNode);
			}

			auto LeafItem = MakeShared<FVcsChangelistTreeItem>(State);
			if (ParentFolder.IsValid())
			{
				LeafItem->Parent = ParentFolder;
				ParentFolder->Children.Add(LeafItem);
			}
			else
			{
				RootItems.Add(LeafItem);
			}
		}
	}
	else if (GroupingMode == EVcsGroupingMode::AssetType)
	{
		TMap<FString, TSharedPtr<FVcsChangelistTreeItem>> TypeGroups;

		for (const auto& State : FilteredFiles)
		{
			FString TypeName = State->AssetClass.IsNone() ? TEXT("Other / Text") : State->AssetClass.ToString();

			TSharedPtr<FVcsChangelistTreeItem>* FoundGroup = TypeGroups.Find(TypeName);
			TSharedPtr<FVcsChangelistTreeItem> GroupItem;

			if (!FoundGroup)
			{
				GroupItem = MakeShared<FVcsChangelistTreeItem>(TypeName, true, EVcsGroupingMode::AssetType);
				TypeGroups.Add(TypeName, GroupItem);
				RootItems.Add(GroupItem);
			}
			else
			{
				GroupItem = *FoundGroup;
			}

			auto LeafItem = MakeShared<FVcsChangelistTreeItem>(State);
			LeafItem->Parent = GroupItem;
			GroupItem->Children.Add(LeafItem);
		}
	}
	else if (GroupingMode == EVcsGroupingMode::Status)
	{
		TMap<EVcsFileStatus, TSharedPtr<FVcsChangelistTreeItem>> StatusGroups;

		for (const auto& State : FilteredFiles)
		{
			TSharedPtr<FVcsChangelistTreeItem>* FoundGroup = StatusGroups.Find(State->Status);
			TSharedPtr<FVcsChangelistTreeItem> GroupItem;

			if (!FoundGroup)
			{
				GroupItem = MakeShared<FVcsChangelistTreeItem>(State->GetStatusText().ToString(), true, EVcsGroupingMode::Status, State->Status);
				StatusGroups.Add(State->Status, GroupItem);
				RootItems.Add(GroupItem);
			}
			else
			{
				GroupItem = *FoundGroup;
			}

			auto LeafItem = MakeShared<FVcsChangelistTreeItem>(State);
			LeafItem->Parent = GroupItem;
			GroupItem->Children.Add(LeafItem);
		}
	}
	else if (GroupingMode == EVcsGroupingMode::DependencyChain)
	{
		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();

		TMap<FString, TSharedPtr<FVcsChangelistTreeItem>> AssetPathToItem;
		TArray<TSharedPtr<FVcsChangelistTreeItem>> AllLeafItems;

		for (const auto& State : FilteredFiles)
		{
			auto LeafItem = MakeShared<FVcsChangelistTreeItem>(State);
			AllLeafItems.Add(LeafItem);
			if (!State->AssetPath.IsEmpty())
			{
				AssetPathToItem.Add(State->AssetPath, LeafItem);
			}
		}

		TSet<TSharedPtr<FVcsChangelistTreeItem>> ChildItems;

		for (const auto& LeafItem : AllLeafItems)
		{
			if (LeafItem->FileState.IsValid() && !LeafItem->FileState->AssetPath.IsEmpty())
			{
				TArray<FName> Dependencies;
				AssetRegistry.GetDependencies(FName(*LeafItem->FileState->AssetPath), Dependencies);

				for (const FName& DepName : Dependencies)
				{
					FString DepStr = DepName.ToString();
					if (TSharedPtr<FVcsChangelistTreeItem>* FoundDep = AssetPathToItem.Find(DepStr))
					{
						if (*FoundDep != LeafItem && !ChildItems.Contains(*FoundDep))
						{
							(*FoundDep)->Parent = LeafItem;
							LeafItem->Children.Add(*FoundDep);
							ChildItems.Add(*FoundDep);
						}
					}
				}
			}
		}

		for (const auto& LeafItem : AllLeafItems)
		{
			if (!ChildItems.Contains(LeafItem))
			{
				RootItems.Add(LeafItem);
			}
		}
	}

	if (TreeView.IsValid())
	{
		TArray<TSharedPtr<FVcsChangelistTreeItem>> ItemsToSelect;
		TFunction<void(TSharedPtr<FVcsChangelistTreeItem>)> RestoreTreeState = [&](TSharedPtr<FVcsChangelistTreeItem> Node)
		{
			if (!Node.IsValid()) return;
			if (Node->bIsGroup)
			{
				const bool bShouldExpand = !PrevCollapsedGroups.Contains(Node->DisplayName);
				TreeView->SetItemExpansion(Node, bShouldExpand);
				for (auto& Child : Node->Children)
				{
					RestoreTreeState(Child);
				}
			}
			else if (Node->FileState.IsValid() && PrevSelectedPaths.Contains(Node->FileState->RelativeFilePath))
			{
				ItemsToSelect.Add(Node);
			}
		};

		for (auto& Item : RootItems)
		{
			RestoreTreeState(Item);
		}
		if (ItemsToSelect.Num() > 0)
		{
			TreeView->SetItemSelection(ItemsToSelect, true);
		}
		TreeView->RequestTreeRefresh();
	}
}

TSharedRef<ITableRow> SVcsChangelistTree::OnGenerateRow(TSharedPtr<FVcsChangelistTreeItem> Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(SVcsChangelistTreeRow, OwnerTable, Item);
}

void SVcsChangelistTree::OnGetChildren(TSharedPtr<FVcsChangelistTreeItem> Item, TArray<TSharedPtr<FVcsChangelistTreeItem>>& OutChildren)
{
	if (Item.IsValid())
	{
		OutChildren = Item->Children;
	}
}

void SVcsChangelistTree::OnTreeSelectionChanged(TSharedPtr<FVcsChangelistTreeItem> SelectedItem, ESelectInfo::Type SelectInfo)
{
	if (SelectedItem.IsValid() && !SelectedItem->bIsGroup && SelectedItem->FileState.IsValid())
	{
		OnFileSelected.ExecuteIfBound(SelectedItem->FileState);
	}

	if (OnSelectionChanged.IsBound() && TreeView.IsValid())
	{
		TArray<TSharedPtr<FVcsChangelistTreeItem>> SelectedItems = TreeView->GetSelectedItems();
		TArray<TSharedPtr<FVcsFileState>> SelectedFiles;
		for (const auto& Item : SelectedItems)
		{
			if (Item.IsValid() && !Item->bIsGroup && Item->FileState.IsValid())
			{
				SelectedFiles.Add(Item->FileState);
			}
		}
		OnSelectionChanged.Execute(SelectedFiles);
	}
}

TSharedPtr<SWidget> SVcsChangelistTree::OnContextMenuOpening()
{
	if (!TreeView.IsValid()) return nullptr;

	TArray<TSharedPtr<FVcsChangelistTreeItem>> Selected = TreeView->GetSelectedItems();
	if (Selected.Num() == 0) return nullptr;

	FMenuBuilder MenuBuilder(true, nullptr);

	TArray<FString> SelectedPaths;
	TArray<FString> ConflictedPaths;
	FString FirstAssetPath;
	bool bHasConflicted = false;

	for (const auto& Item : Selected)
	{
		if (Item.IsValid() && !Item->bIsGroup && Item->FileState.IsValid())
		{
			SelectedPaths.Add(Item->FileState->LocalFilePath);
			if (Item->FileState->Status == EVcsFileStatus::Conflicted)
			{
				bHasConflicted = true;
				ConflictedPaths.Add(Item->FileState->LocalFilePath);
			}
			if (FirstAssetPath.IsEmpty())
			{
				FirstAssetPath = Item->FileState->AssetPath;
			}
		}
	}

	// 1. Conflict Resolution Section
	if (bHasConflicted && ConflictedPaths.Num() > 0)
	{
		MenuBuilder.BeginSection("VCSConflictResolution", LOCTEXT("ConflictResolutionHeader", "Conflict Resolution"));
		{
			FString TargetConflictPath = ConflictedPaths[0];

			MenuBuilder.AddMenuEntry(
				LOCTEXT("AcceptMineEntry", "Accept Mine (Keep Local / Ours)"),
				LOCTEXT("AcceptMineTooltip", "Resolve conflict by keeping your local changes and marking resolved"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "GenericCommands.Undo"),
				FUIAction(FExecuteAction::CreateLambda([this, TargetConflictPath]()
				{
					OnResolveConflict.ExecuteIfBound(TargetConflictPath, 0);
				}))
			);

			MenuBuilder.AddMenuEntry(
				LOCTEXT("AcceptTheirsEntry", "Accept Theirs (Take Remote / Incoming)"),
				LOCTEXT("AcceptTheirsTooltip", "Resolve conflict by overwriting with remote changes and marking resolved"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "GenericCommands.Redo"),
				FUIAction(FExecuteAction::CreateLambda([this, TargetConflictPath]()
				{
					OnResolveConflict.ExecuteIfBound(TargetConflictPath, 1);
				}))
			);

			MenuBuilder.AddMenuEntry(
				LOCTEXT("LaunchMergeToolEntry", "Launch 3-Way Merge Tool..."),
				LOCTEXT("LaunchMergeToolTooltip", "Open P4Merge, Beyond Compare, or VS Code to resolve conflict"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Diff"),
				FUIAction(FExecuteAction::CreateLambda([this, TargetConflictPath]()
				{
					OnResolveConflict.ExecuteIfBound(TargetConflictPath, 2);
				}))
			);
		}
		MenuBuilder.EndSection();
	}

	// 2. Diff Section
	if (SelectedPaths.Num() == 1)
	{
		FString SinglePath = SelectedPaths[0];
		FString Ext = FPaths::GetExtension(SinglePath).ToLower();
		bool bIsBinaryAsset = (Ext == TEXT("uasset") || Ext == TEXT("umap"));

		if (bIsBinaryAsset)
		{
			MenuBuilder.AddMenuEntry(
				LOCTEXT("VisualDiffMenuEntry", "Visual Diff (Unreal Graph)"),
				LOCTEXT("VisualDiffMenuEntryTooltip", "Launch Unreal Engine's visual node graph diff tool against HEAD"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Diff"),
				FUIAction(FExecuteAction::CreateLambda([SinglePath]()
				{
					FVcsAssetDiffEngine::LaunchVisualDiff(SinglePath);
				}))
			);
		}

		MenuBuilder.AddMenuEntry(
			LOCTEXT("DiffMenuEntry", "Diff File Changes"),
			LOCTEXT("DiffMenuEntryTooltip", "Inspect line-by-line diff or asset metadata changes"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Diff"),
			FUIAction(FExecuteAction::CreateLambda([this, SinglePath]()
			{
				OnRequestDiff.ExecuteIfBound(SinglePath);
			}))
		);
	}

	// 3. Dependencies
	if (!FirstAssetPath.IsEmpty())
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("SelectDepsMenuEntry", "Select Related Dependencies"),
			LOCTEXT("SelectDepsTooltip", "Auto-select all assets referenced by or referencing this asset"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Hierarchy"),
			FUIAction(FExecuteAction::CreateLambda([this, FirstAssetPath]()
			{
				SelectRelatedDependencies(FirstAssetPath);
			}))
		);
	}

	// 4. Locking Section
	if (SelectedPaths.Num() > 0)
	{
		MenuBuilder.AddMenuSeparator();
		MenuBuilder.AddMenuEntry(
			LOCTEXT("LockFilesMenuEntry", "Lock Selected File(s) (LFS Lock)"),
			LOCTEXT("LockFilesTooltip", "Lock these files on the server to prevent teammates from editing them concurrently"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Lock"),
			FUIAction(FExecuteAction::CreateLambda([this, SelectedPaths]()
			{
				OnLockUnlock.ExecuteIfBound(SelectedPaths, true);
			}))
		);

		MenuBuilder.AddMenuEntry(
			LOCTEXT("UnlockFilesMenuEntry", "Unlock Selected File(s)"),
			LOCTEXT("UnlockFilesTooltip", "Release server lock for selected files"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Unlock"),
			FUIAction(FExecuteAction::CreateLambda([this, SelectedPaths]()
			{
				OnLockUnlock.ExecuteIfBound(SelectedPaths, false);
			}))
		);
	}

	// 5. File Operations
	if (SelectedPaths.Num() > 0)
	{
		MenuBuilder.AddMenuSeparator();
		MenuBuilder.AddMenuEntry(
			LOCTEXT("RevertMenuEntry", "Revert Selected File(s)..."),
			LOCTEXT("RevertMenuEntryTooltip", "Permanently discard local modifications for the selected files"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "GenericCommands.Undo"),
			FUIAction(FExecuteAction::CreateLambda([this, SelectedPaths]()
			{
				OnRequestRevert.ExecuteIfBound(SelectedPaths);
			}))
		);

		MenuBuilder.AddMenuEntry(
			LOCTEXT("ExploreMenuEntry", "Show in Explorer"),
			LOCTEXT("ExploreMenuEntryTooltip", "Open the containing directory in system file explorer"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.FolderOpen"),
			FUIAction(FExecuteAction::CreateLambda([SelectedPaths]()
			{
				if (SelectedPaths.Num() > 0)
				{
					FPlatformProcess::ExploreFolder(*FPaths::GetPath(SelectedPaths[0]));
				}
			}))
		);
	}

	return MenuBuilder.MakeWidget();
}

#undef LOCTEXT_NAMESPACE
