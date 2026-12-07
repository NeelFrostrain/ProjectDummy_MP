// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Core/IVcsProvider.h"
#include "Core/VcsTypes.h"
#include "Widgets/Views/SListView.h"

/**
 * Interactive Shelve / Stash Shelf Manager widget.
 * Allows viewing, previewing, applying, popping, and dropping stashed/shelved changes.
 */
class UE_VCS_PRO_API SVcsShelveManager : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVcsShelveManager) {}
		SLATE_EVENT(FSimpleDelegate, OnShelveRestored)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Refresh shelves list from provider */
	void Refresh();

private:
	TArray<TSharedPtr<FVcsShelveEntry>> ShelveEntries;
	TSharedPtr<FVcsShelveEntry> SelectedShelve;

	TSharedPtr<SListView<TSharedPtr<FVcsShelveEntry>>> ShelveListView;
	TSharedPtr<SVerticalBox> FilesPreviewBox;
	FSimpleDelegate OnShelveRestored;

	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<FVcsShelveEntry> Item, const TSharedRef<STableViewBase>& OwnerTable);
	void OnSelectionChanged(TSharedPtr<FVcsShelveEntry> SelectedItem, ESelectInfo::Type SelectInfo);
	void RebuildFilesPreview();

	void ApplySelectedShelve(bool bPop);
	void DropSelectedShelve();
};
