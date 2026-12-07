// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Core/IVcsProvider.h"
#include "Core/VcsTypes.h"

DECLARE_DELEGATE_OneParam(FOnVcsViewRefHistory, const FString& /* RefName */);

/**
 * Branches & Tags tab widget: lists local branches, remote branches, and Git tags
 * with Current Branch, Remote, Release Tag, Detached HEAD badges, upstream ahead/behind,
 * branch checkout/create/delete actions, and View History integration.
 */
class UE_VCS_PRO_API SVcsBranchesTagsView : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVcsBranchesTagsView) {}
		SLATE_ARGUMENT(TSharedPtr<IVcsProvider>, Provider)
		SLATE_EVENT(FOnVcsViewRefHistory, OnViewHistoryRequested)
		SLATE_EVENT(FSimpleDelegate, OnBranchChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetProvider(TSharedPtr<IVcsProvider> InProvider);
	void Refresh();

private:
	TSharedPtr<IVcsProvider> ActiveProvider;
	FOnVcsViewRefHistory OnViewHistoryRequested;
	FSimpleDelegate OnBranchChanged;

	bool bIsDetachedHead = false;
	FString CurrentBranchDisplay;
	FString FilterText;
	FString LoadError;
	uint64 LoadGeneration = 0;

	TArray<TSharedPtr<FVcsRefEntry>> AllRefs;
	TArray<TSharedPtr<FVcsRefEntry>> FilteredRefs;
	TSharedPtr<SListView<TSharedPtr<FVcsRefEntry>>> RefListView;
	TSharedPtr<SEditableTextBox> FilterTextBox;
	TSharedPtr<SEditableTextBox> NewBranchTextBox;

	void ApplyFilter();
	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<FVcsRefEntry> Item, const TSharedRef<STableViewBase>& OwnerTable);
	void CreateBranch();
	void CheckoutBranch(const FString& BranchName);
	void DeleteBranch(const FString& BranchName);
};
