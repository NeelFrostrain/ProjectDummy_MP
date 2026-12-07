// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Core/VcsTypes.h"

enum class EVcsDiffViewMode : uint8
{
	Unified,
	Split
};

/**
 * Visual diff viewer supporting structured Unified and Split (side-by-side) text diffs
 * with dual gutters, line numbers, prefix glyphs, wrap toggle, hunk navigation,
 * and binary/Level actor diff inspectors.
 */
class UE_VCS_PRO_API SVcsDiffViewer : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVcsDiffViewer) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Displays the diff result for a file */
	void SetDiff(const FVcsDiffResult& InDiff);

	/** Clear the diff viewer */
	void Clear();

	/** Universal raw unified diff parser */
	static void ParseRawDiff(const FString& RawDiff, TArray<FVcsDiffLine>& OutLines);

private:
	FVcsDiffResult CurrentDiff;
	EVcsDiffViewMode ViewMode = EVcsDiffViewMode::Unified;
	bool bWrapLines = false;

	TArray<TSharedPtr<SWidget>> HunkHeaderWidgets;
	int32 CurrentHunkIndex = 0;

	TSharedPtr<SVerticalBox> HeaderToolbarBox;
	TSharedPtr<SScrollBox> DiffScrollBox;
	TSharedPtr<SVerticalBox> DiffContentBox;

	void BuildHeaderToolbar();
	void BuildTextDiffView();
	void BuildUnifiedDiffView();
	void BuildSplitDiffView();
	void BuildBinaryDiffView();

	void NavigateHunk(int32 Direction);
	FLinearColor GetExtensionPillColor(const FString& InExt) const;
};
