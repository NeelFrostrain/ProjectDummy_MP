// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/STreeView.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Core/VcsTypes.h"

class SVcsChangelistTree;

/**
 * Tree node representing either a group header or an individual file
 */
class UE_VCS_PRO_API FVcsChangelistTreeItem : public TSharedFromThis<FVcsChangelistTreeItem>
{
public:
	FVcsChangelistTreeItem(const FString& InDisplayName, bool bInIsGroup, EVcsGroupingMode InGroupMode = EVcsGroupingMode::Folder, EVcsFileStatus InGroupStatus = EVcsFileStatus::Unknown)
		: DisplayName(InDisplayName), bIsGroup(bInIsGroup), GroupMode(InGroupMode), GroupStatus(InGroupStatus)
	{
	}

	FVcsChangelistTreeItem(TSharedPtr<FVcsFileState> InFileState)
		: DisplayName(InFileState->GetFileName()), bIsGroup(false), FileState(InFileState)
	{
	}

	FString DisplayName;
	bool bIsGroup = false;
	EVcsGroupingMode GroupMode = EVcsGroupingMode::Folder;
	EVcsFileStatus GroupStatus = EVcsFileStatus::Unknown;
	TSharedPtr<FVcsFileState> FileState;
	TArray<TSharedPtr<FVcsChangelistTreeItem>> Children;
	TWeakPtr<FVcsChangelistTreeItem> Parent;

	bool IsChecked() const;
	void SetChecked(bool bChecked);
	void ToggleChecked();
	ECheckBoxState GetCheckBoxState() const;
	int32 GetTotalFileCount() const;
};

DECLARE_DELEGATE_OneParam(FOnVcsFileSelected, TSharedPtr<FVcsFileState>);
DECLARE_DELEGATE_OneParam(FOnVcsSelectionChanged, const TArray<TSharedPtr<FVcsFileState>>&);
DECLARE_DELEGATE_OneParam(FOnVcsRequestDiff, const FString& /* FilePath */);
DECLARE_DELEGATE_OneParam(FOnVcsRequestRevert, const TArray<FString>& /* FilePaths */);
DECLARE_DELEGATE_TwoParams(FOnVcsResolveConflict, const FString& /* FilePath */, uint8 /* 0=Mine, 1=Theirs, 2=External */);
DECLARE_DELEGATE_TwoParams(FOnVcsLockUnlock, const TArray<FString>& /* FilePaths */, bool /* bLock */);
DECLARE_DELEGATE(FOnVcsRefreshRequested);

/**
 * Tree widget displaying changed files in true hierarchical Tree format (Folder hierarchy)
 * or Flat List format, as well as Asset Type, Status, and Dependency Chain modes.
 */
class UE_VCS_PRO_API SVcsChangelistTree : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVcsChangelistTree) {}
		SLATE_EVENT(FOnVcsFileSelected, OnFileSelected)
		SLATE_EVENT(FOnVcsSelectionChanged, OnSelectionChanged)
		SLATE_EVENT(FOnVcsRequestDiff, OnRequestDiff)
		SLATE_EVENT(FOnVcsRequestRevert, OnRequestRevert)
		SLATE_EVENT(FOnVcsResolveConflict, OnResolveConflict)
		SLATE_EVENT(FOnVcsLockUnlock, OnLockUnlock)
		SLATE_EVENT(FOnVcsRefreshRequested, OnRefreshRequested)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Sets the file states and rebuilds the tree hierarchy */
	void SetFiles(const TArray<FVcsFileState>& InFiles);

	/** Sets grouping mode (Folder, AssetType, Status, DependencyChain, Flat) */
	void SetGroupingMode(EVcsGroupingMode InMode);

	/** Gets current grouping mode */
	EVcsGroupingMode GetGroupingMode() const { return GroupingMode; }

	/** Sets text filter query */
	void SetFilterText(const FText& InFilter);

	/** Select all or deselect all items */
	void SetAllChecked(bool bChecked);

	/** Inverts the checked state of all files */
	void InvertSelection();

	/** Get list of all currently checked file states */
	TArray<FVcsFileState> GetCheckedFiles() const;

	/** Total bytes across all currently checked files */
	int64 GetTotalCheckedBytes() const;

	/** Get list of all files currently tracked in the tree */
	const TArray<TSharedPtr<FVcsFileState>>& GetAllFileStates() const { return AllFileStates; }

	/** Select dependent assets for the currently highlighted asset */
	void SelectRelatedDependencies(const FString& AssetPackageName);

	/** Set loading state with optional status text */
	void SetLoading(bool bInLoading, const FText& InStatus = FText::GetEmpty());

	/** Set error state with explanatory message */
	void SetError(const FText& InError);

	/** Clear error and return to tree/clean view */
	void ClearError();

private:
	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<FVcsChangelistTreeItem> Item, const TSharedRef<STableViewBase>& OwnerTable);
	void OnGetChildren(TSharedPtr<FVcsChangelistTreeItem> Item, TArray<TSharedPtr<FVcsChangelistTreeItem>>& OutChildren);
	void OnTreeSelectionChanged(TSharedPtr<FVcsChangelistTreeItem> SelectedItem, ESelectInfo::Type SelectInfo);
	TSharedPtr<SWidget> OnContextMenuOpening();

	void RebuildTree();
	void UpdateStateSwitcher();

	EVcsGroupingMode GroupingMode = EVcsGroupingMode::Folder;
	FText FilterText;
	bool bIsLoading = false;
	FText LoadingStatusText;
	bool bHasError = false;
	FText ErrorMessage;

	TArray<TSharedPtr<FVcsFileState>> AllFileStates;
	TArray<TSharedPtr<FVcsChangelistTreeItem>> RootItems;
	TSharedPtr<STreeView<TSharedPtr<FVcsChangelistTreeItem>>> TreeView;
	TSharedPtr<SWidgetSwitcher> StateSwitcher;
	TSharedPtr<STextBlock> LoadingTextBlock;
	TSharedPtr<STextBlock> ErrorTextBlock;

	FOnVcsFileSelected OnFileSelected;
	FOnVcsSelectionChanged OnSelectionChanged;
	FOnVcsRequestDiff OnRequestDiff;
	FOnVcsRequestRevert OnRequestRevert;
	FOnVcsResolveConflict OnResolveConflict;
	FOnVcsLockUnlock OnLockUnlock;
	FOnVcsRefreshRequested OnRefreshRequested;
};
