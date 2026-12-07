// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Core/VcsTypes.h"

/**
 * Interactive UI widget for viewing memory.md sessions, team history, and open tasks
 */
class UE_VCS_PRO_API SVcsMemoryLogView : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVcsMemoryLogView) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Refresh sessions and open items from memory.md */
	void Refresh();

private:
	TSharedPtr<SVerticalBox> SessionsContainer;
	TSharedPtr<SVerticalBox> OpenItemsContainer;
	TSharedPtr<class SEditableTextBox> NewTaskInput;

	void RebuildView();
	void ToggleOpenItem(int32 LineIndex, bool bChecked);
	void AddNewTask(const FString& InTaskDescription);
};
