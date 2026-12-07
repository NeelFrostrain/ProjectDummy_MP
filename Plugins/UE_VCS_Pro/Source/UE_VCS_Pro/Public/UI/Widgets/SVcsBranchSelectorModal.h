// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Core/IVcsProvider.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Input/SEditableTextBox.h"

/**
 * Interactive Branch Manager and Switcher modal dialog.
 * Allows searching branches, switching branches, creating new branches, and deleting branches.
 */
class UE_VCS_PRO_API SVcsBranchSelectorModal : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVcsBranchSelectorModal) {}
		SLATE_ARGUMENT(TSharedPtr<IVcsProvider>, Provider)
		SLATE_ARGUMENT(TSharedPtr<SWindow>, ParentWindow)
		SLATE_EVENT(FSimpleDelegate, OnBranchSwitched)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Open as a modal window */
	static void OpenModal(TSharedPtr<IVcsProvider> InProvider, FSimpleDelegate InOnBranchSwitched = FSimpleDelegate());

private:
	TSharedPtr<IVcsProvider> ActiveProvider;
	TWeakPtr<SWindow> ParentWindow;
	FSimpleDelegate OnBranchSwitched;

	FString CurrentBranch;
	TArray<TSharedPtr<FString>> AllBranches;
	TArray<TSharedPtr<FString>> FilteredBranches;

	TSharedPtr<SListView<TSharedPtr<FString>>> BranchListView;
	TSharedPtr<SEditableTextBox> FilterTextBox;
	TSharedPtr<SEditableTextBox> NewBranchTextBox;

	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<FString> Item, const TSharedRef<STableViewBase>& OwnerTable);
	void RebuildBranchList();
	void SwitchToBranch(const FString& BranchName);
	void CreateNewBranch();
	void DeleteSelectedBranch();
};
