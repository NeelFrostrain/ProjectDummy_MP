// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Core/IVcsProvider.h"
#include "Core/VcsTypes.h"

class SVcsDiffViewer;

/**
 * Repository-wide paged Git commit history browser with branch/tag scope selector,
 * full-scope search (message, author, SHA), commit detail inspector, and historical file diffing.
 */
class UE_VCS_PRO_API SVcsRepoHistoryView : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVcsRepoHistoryView) {}
		SLATE_ARGUMENT(TSharedPtr<IVcsProvider>, Provider)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Set or switch active provider and reload refs/history */
	void SetProvider(TSharedPtr<IVcsProvider> InProvider);

	/** Set the history ref scope (branch, tag, or HEAD) and load page 1 */
	void SetTargetRef(const FString& InRefName);

	/** Reload refs and reset to page 1 */
	void Refresh();

private:
	static constexpr int32 PageSize = 50;

	TSharedPtr<IVcsProvider> ActiveProvider;
	FString SelectedRefName;
	FString SearchQuery;

	TArray<TSharedPtr<FString>> RefOptions;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> RefComboBox;
	TSharedPtr<SEditableTextBox> SearchTextBox;

	TArray<TSharedPtr<FVcsCommitDetails>> Commits;
	TSharedPtr<SListView<TSharedPtr<FVcsCommitDetails>>> CommitListView;
	TSharedPtr<FVcsCommitDetails> SelectedCommit;
	TSharedPtr<FVcsCommitDetails> SelectedCommitDetails;

	TArray<TSharedPtr<FVcsCommitChangedFile>> ChangedFiles;
	TSharedPtr<SListView<TSharedPtr<FVcsCommitChangedFile>>> ChangedFilesListView;
	TSharedPtr<SVerticalBox> CommitDetailHeaderBox;
	TSharedPtr<SVcsDiffViewer> InlineDiffViewer;

	bool bIsLoadingPage = false;
	bool bIsLoadingDetails = false;
	bool bHasMore = false;
	bool bIsEmptyRepo = false;
	FString HistoryError;
	FString DetailError;

	uint64 HistoryGeneration = 0;
	uint64 DetailGeneration = 0;

	void RefreshRefsAsync();
	void LoadHistoryPage(bool bReset);
	void OnCommitSelected(TSharedPtr<FVcsCommitDetails> Item, ESelectInfo::Type SelectInfo);
	void OnChangedFileSelected(TSharedPtr<FVcsCommitChangedFile> FileItem, ESelectInfo::Type SelectInfo);
	void OpenDiffForFile(const FVcsCommitChangedFile& FileItem, bool bForceVisual);

	TSharedRef<ITableRow> OnGenerateCommitRow(TSharedPtr<FVcsCommitDetails> Item, const TSharedRef<STableViewBase>& OwnerTable);
	TSharedRef<ITableRow> OnGenerateChangedFileRow(TSharedPtr<FVcsCommitChangedFile> Item, const TSharedRef<STableViewBase>& OwnerTable);
	void RebuildCommitDetailHeader();
};
