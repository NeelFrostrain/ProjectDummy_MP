// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Core/VcsTypes.h"
#include "Core/IVcsProvider.h"

DECLARE_DELEGATE(FOnVcsHistoryVersionRestored);
DECLARE_DELEGATE_TwoParams(FOnVcsHistoryDiffRequested, const FString& /* FilePath */, const FString& /* Revision */);

/**
 * Interactive Revision History & Blame timeline widget with one-click safe version restoration and visual diffing
 */
class UE_VCS_PRO_API SVcsHistoryView : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVcsHistoryView) {}
		SLATE_EVENT(FOnVcsHistoryVersionRestored, OnVersionRestored)
		SLATE_EVENT(FOnVcsHistoryDiffRequested, OnDiffRequested)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Set current history items to display */
	void SetHistory(const FString& InFilePath, const TArray<FVcsHistoryEntry>& InEntries, TSharedPtr<IVcsProvider> InProvider);

	/** Clear the history view */
	void Clear();

private:
	FString CurrentFilePath;
	TSharedPtr<IVcsProvider> ActiveProvider;
	TSharedPtr<SVerticalBox> HistoryListContainer;
	FOnVcsHistoryVersionRestored OnVersionRestored;
	FOnVcsHistoryDiffRequested OnDiffRequested;

	void RestoreVersion(const FVcsHistoryEntry& Entry);
	void DiffWithRevision(const FVcsHistoryEntry& Entry);
};
