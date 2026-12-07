// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Core/IVcsProvider.h"
#include "Core/VcsTypes.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"

class SVcsChangelistTree;
class SVcsDiffViewer;
class SVcsHistoryView;
class SVcsMemoryLogView;
class SVcsRepoHistoryView;
class SVcsBranchesTagsView;
class SVcsShelveManager;

enum class EVcsSubmitMainTab : uint8
{
	Changes,
	History,
	BranchesAndTags,
	Stashes
};

enum class EVcsRightTab : uint8
{
	Diff,
	History,
	Details,
	MemoryLog
};

/**
 * Main UE-VCS-Pro Submit and Version Control Dialog Window
 */
class UE_VCS_PRO_API SVcsSubmitDialog : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVcsSubmitDialog) {}
		SLATE_ARGUMENT(TSharedPtr<IVcsProvider>, Provider)
	SLATE_END_ARGS()

	virtual ~SVcsSubmitDialog() override;

	void Construct(const FArguments& InArgs);

	/** Open or focus the submit dialog as an Editor window/modal */
	static void OpenDialog(TSharedPtr<IVcsProvider> InProvider = nullptr);

	/** Execute a safe revert flow (separating tracked reverts from untracked deletions with backup) */
	static void ExecuteSafeRevert(
		TSharedPtr<IVcsProvider> Provider,
		const TArray<FString>& FilePaths,
		TFunction<void(bool bSuccess, bool bNeedsRefresh)> OnFinished = nullptr
	);

	/** Execute a safe sync flow (preview incoming changes, dirty package check, merge/rebase, continue/abort) */
	static void ExecuteSafeSync(
		TSharedPtr<IVcsProvider> Provider,
		TFunction<void(bool bSuccess, bool bNeedsRefresh)> OnFinished = nullptr
	);

	/** Refresh working copy and status asynchronously */
	void Refresh(bool bForceFullScan = false);

private:
	FDelegateHandle ProgressDelegateHandle;
	FDelegateHandle CompletedDelegateHandle;
	TSharedPtr<IVcsProvider> ActiveProvider;
	FVcsStatus CurrentStatus;
	TArray<FVcsFileState> CurrentFiles;
	TSharedPtr<FVcsFileState> SelectedFileState;

	// UI Sub-widgets
	TSharedPtr<SVcsChangelistTree> ChangelistTree;
	TSharedPtr<SVcsDiffViewer> DiffViewer;
	TSharedPtr<SVcsHistoryView> HistoryView;
	TSharedPtr<SVcsMemoryLogView> MemoryLogView;
	TSharedPtr<SVcsRepoHistoryView> RepoHistoryView;
	TSharedPtr<SVcsBranchesTagsView> BranchesTagsView;
	TSharedPtr<SVcsShelveManager> ShelveManager;
	TSharedPtr<SWidgetSwitcher> MainTabSwitcher;
	TSharedPtr<SWidgetSwitcher> TabSwitcher;
	EVcsSubmitMainTab ActiveMainTab = EVcsSubmitMainTab::Changes;
	TSharedPtr<SMultiLineEditableTextBox> DescriptionTextBox;
	TSharedPtr<SEditableTextBox> FilterTextBox;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> GroupingComboBox;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> TemplateComboBox;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> ProviderComboBox;

	// Options data
	TArray<TSharedPtr<FString>> GroupingOptions;
	TArray<TSharedPtr<FString>> TemplateOptions;
	TArray<TSharedPtr<FString>> ProviderOptions;

	// Right Tab Widgets
	TSharedPtr<SVerticalBox> DetailsContentBox;
	EVcsRightTab ActiveTab = EVcsRightTab::Diff;

	// Status & Progress UI
	FText StatusMessage;
	float ProgressPercent = 0.0f;
	bool bIsBusy = false;

	// Key navigation
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual bool SupportsKeyboardFocus() const override { return true; }

	// Validation helpers
	bool IsDescriptionLengthValid() const;
	bool IsTicketValid() const;

	// Callbacks
	void OnFileSelected(TSharedPtr<FVcsFileState> File);
	void OnRequestDiff(const FString& FilePath);
	void OnRequestRevert(const TArray<FString>& FilePaths);
	FReply OnSubmitClicked(bool bQuickSubmit);
	FReply OnShelveClicked();
	FReply OnRevertClicked();
	FReply OnSyncClicked();
	FReply OnPushClicked();
	FReply OnSyncAndRebuildClicked();
	FReply OnRefreshClicked();
	FReply OnCancelClicked();

	void SetActiveMainTab(EVcsSubmitMainTab Tab);
	void SetActiveTab(EVcsRightTab Tab);
	TSharedRef<SWidget> BuildMainTabBar();
	void SwitchProvider(const FString& ProviderName);
	void ApplyTemplate(TSharedPtr<FString> SelectedTemplate, ESelectInfo::Type SelectInfo);
	void PromptLinkTicket();
	void RequestUnlockSelected();
	void RebuildDetailsTab();

	void AutoGenerateCommitMessage();
	FString BuildSmartCommitMessage(const TArray<FVcsFileState>& InFiles) const;

	TSharedRef<SWidget> GenerateHeaderActionsMenu();
	TSharedRef<SWidget> GenerateFooterMoreMenu();
	void TriggerSync();
	void TriggerPush();
	void TriggerSyncAndRebuild();
	void TriggerRefresh();

	TSharedRef<SWidget> BuildHeaderWidget();
	TSharedRef<SWidget> BuildLeftPanel();
	TSharedRef<SWidget> BuildRightPanel();
	TSharedRef<SWidget> BuildBottomPanel();
};
