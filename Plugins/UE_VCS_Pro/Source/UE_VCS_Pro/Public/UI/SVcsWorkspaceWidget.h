// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Core/IVcsProvider.h"
#include "Core/VcsTypes.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SComboBox.h"

class SVcsChangelistTree;
class SVcsDiffViewer;
class SVcsHistoryView;
class SVcsShelveManager;
class SVcsMemoryLogView;

enum class EVcsWorkspaceTab : uint8
{
	Diff,
	History,
	Shelves,
	MemoryLog,
	Details
};

/**
 * Full 2-panel IDE Workspace for UE-VCS-Pro dockable Nomad tab.
 * Houses the changelist hierarchy on the left and diff / history / shelves / memory tools on the right.
 */
class UE_VCS_PRO_API SVcsWorkspaceWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVcsWorkspaceWidget) {}
		SLATE_ARGUMENT(TSharedPtr<IVcsProvider>, Provider)
	SLATE_END_ARGS()

	virtual ~SVcsWorkspaceWidget() override;

	void Construct(const FArguments& InArgs);

	/** Refresh working copy and status */
	void Refresh(bool bForce = false);

private:
	TSharedPtr<IVcsProvider> ActiveProvider;
	FVcsStatus CurrentStatus;
	TArray<FVcsFileState> CurrentFiles;
	TSharedPtr<FVcsFileState> SelectedFileState;
	EVcsWorkspaceTab ActiveTab = EVcsWorkspaceTab::Diff;

	// UI Components
	TSharedPtr<SVcsChangelistTree> ChangelistTree;
	TSharedPtr<SVcsDiffViewer> DiffViewer;
	TSharedPtr<SVcsHistoryView> HistoryView;
	TSharedPtr<SVcsShelveManager> ShelveManager;
	TSharedPtr<SVcsMemoryLogView> MemoryLogView;
	TSharedPtr<SVerticalBox> DetailsContentBox;
	TSharedPtr<SWidgetSwitcher> TabSwitcher;

	TSharedPtr<SEditableTextBox> FilterTextBox;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> GroupingComboBox;
	TArray<TSharedPtr<FString>> GroupingOptions;

	FDelegateHandle ProgressHandle;
	FDelegateHandle CompletedHandle;
	FDelegateHandle RemotePollerHandle;

	// Layout Builders
	TSharedRef<SWidget> BuildLeftPanel();
	TSharedRef<SWidget> BuildRightPanel();
	TSharedRef<SWidget> BuildHeaderToolbar();

	void SetActiveTab(EVcsWorkspaceTab Tab);
	void OnFileSelected(TSharedPtr<FVcsFileState> File);
	void OnRequestDiff(const FString& FilePath);
	void OnRequestRevert(const TArray<FString>& FilePaths);
	void OnResolveConflict(const FString& FilePath, uint8 Mode);
	void OnLockUnlock(const TArray<FString>& FilePaths, bool bLock);

	void OpenBranchManager();
	void OpenSubmitWindow();
	void RebuildDetailsTab();
};
