// Copyright CyronicStudio. All Rights Reserved.

#include "UI/Widgets/SVcsMemoryLogView.h"
#include "Core/VcsMemoryLogger.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Styling/AppStyle.h"
#include "Misc/FileHelper.h"

#define LOCTEXT_NAMESPACE "SVcsMemoryLogView"

void SVcsMemoryLogView::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(6.0f)
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			[
				SNew(SVerticalBox)
				// Open Items Section
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 10.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
					.Padding(8.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 0.0f, 0.0f, 6.0f)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							[
								SNew(STextBlock)
								.Text(LOCTEXT("OpenItemsTitle", "Open Tasks & AI Context (memory.md)"))
								.Font(FAppStyle::GetFontStyle("BoldFont"))
							]
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							[
								SNullWidget::NullWidget
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							[
								SNew(SButton)
								.Text(LOCTEXT("RefreshMemoryBtn", "Refresh"))
								.OnClicked_Lambda([this]()
								{
									Refresh();
									return FReply::Handled();
								})
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SAssignNew(OpenItemsContainer, SVerticalBox)
						]
						// Add Task Row
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 6.0f, 0.0f, 0.0f)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.Padding(0.0f, 0.0f, 4.0f, 0.0f)
							[
								SAssignNew(NewTaskInput, SEditableTextBox)
								.HintText(LOCTEXT("NewTaskHint", "Add a new task to memory.md..."))
								.OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type CommitType)
								{
									if (CommitType == ETextCommit::OnEnter)
									{
										AddNewTask(Text.ToString());
									}
								})
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							[
								SNew(SButton)
								.Text(LOCTEXT("AddTaskBtn", "Add Task"))
								.OnClicked_Lambda([this]()
								{
									if (NewTaskInput.IsValid())
									{
										AddNewTask(NewTaskInput->GetText().ToString());
									}
									return FReply::Handled();
								})
							]
						]
					]
				]
				// Recent Sessions Section
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("RecentSessionsTitle", "Recent Activity & Sessions"))
					.Font(FAppStyle::GetFontStyle("BoldFont"))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(SessionsContainer, SVerticalBox)
				]
			]
		]
	];

	Refresh();
}

void SVcsMemoryLogView::Refresh()
{
	RebuildView();
}

void SVcsMemoryLogView::RebuildView()
{
	if (!OpenItemsContainer.IsValid() || !SessionsContainer.IsValid()) return;

	OpenItemsContainer->ClearChildren();
	SessionsContainer->ClearChildren();

	FString MemoryContent = FVcsMemoryLogger::Get().ReadFullLog();
	TArray<FString> Lines;
	MemoryContent.ParseIntoArrayLines(Lines, false);

	// Parse Open items
	int32 OpenItemCount = 0;
	for (int32 i = 0; i < Lines.Num(); ++i)
	{
		const FString& Line = Lines[i];
		if (Line.TrimStartAndEnd().StartsWith(TEXT("- [ ]")) || Line.TrimStartAndEnd().StartsWith(TEXT("- [x]")))
		{
			bool bChecked = Line.Contains(TEXT("[x]"));
			FString ItemText = Line.RightChop(Line.Find(TEXT("]")) + 1).TrimStartAndEnd();

			if (ItemText == TEXT("(none yet — populated automatically as work happens)"))
			{
				continue;
			}

			OpenItemCount++;
			int32 CurrentLineIndex = i;

			OpenItemsContainer->AddSlot()
				.AutoHeight()
				.Padding(2.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(2.0f, 0.0f)
					[
						SNew(SCheckBox)
						.IsChecked(bChecked ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
						.OnCheckStateChanged_Lambda([this, CurrentLineIndex](ECheckBoxState NewState)
						{
							ToggleOpenItem(CurrentLineIndex, NewState == ECheckBoxState::Checked);
						})
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(ItemText))
						.ColorAndOpacity(bChecked ? FSlateColor::UseSubduedForeground() : FSlateColor::UseForeground())
					]
				];
		}
	}

	if (OpenItemCount == 0)
	{
		OpenItemsContainer->AddSlot()
			.Padding(4.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NoOpenItems", "No active pending tasks logged."))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			];
	}

	// Parse Sessions
	TArray<FVcsSessionLogEntry> Sessions = FVcsMemoryLogger::Get().ParseRecentSessions(10);
	if (Sessions.Num() == 0)
	{
		SessionsContainer->AddSlot()
			.Padding(12.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NoSessionsLogged", "No session history recorded yet."))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			];
		return;
	}

	for (const FVcsSessionLogEntry& Session : Sessions)
	{
		FLinearColor ActionColor = FLinearColor(0.2f, 0.7f, 0.3f, 1.0f);
		if (Session.Action.Contains(TEXT("Revert"))) ActionColor = FLinearColor(0.9f, 0.5f, 0.2f, 1.0f);
		else if (Session.Action.Contains(TEXT("Sync"))) ActionColor = FLinearColor(0.2f, 0.5f, 0.9f, 1.0f);

		SessionsContainer->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
				.Padding(FMargin(8.0f, 6.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 4.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBorder)
							.BorderBackgroundColor(ActionColor)
							.Padding(FMargin(6.0f, 2.0f))
							[
								SNew(STextBlock)
								.Text(FText::FromString(Session.Action))
								.Font(FAppStyle::GetFontStyle("SmallFontBold"))
								.ColorAndOpacity(FLinearColor::Black)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(8.0f, 0.0f)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(FText::FromString(FString::Printf(TEXT("%s (%s)"), *Session.BackendName, *Session.BranchOrChangelist)))
							.Font(FAppStyle::GetFontStyle("BoldFont"))
						]
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.HAlign(HAlign_Right)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(FText::FromString(Session.Timestamp != FDateTime::MinValue() ? Session.Timestamp.ToString(TEXT("%Y-%m-%d %H:%M")) : TEXT("")))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.Font(FAppStyle::GetFontStyle("SmallFont"))
						]
					]
					// Description
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 2.0f)
					[
						SNew(STextBlock)
						.Text(FText::FromString(Session.Description.IsEmpty() ? Session.Result : Session.Description))
						.AutoWrapText(true)
					]
				]
			];
	}
}

void SVcsMemoryLogView::ToggleOpenItem(int32 LineIndex, bool bChecked)
{
	FString MemoryPath = FVcsMemoryLogger::Get().GetMemoryFilePath();
	TArray<FString> Lines;
	if (FFileHelper::LoadFileToStringArray(Lines, *MemoryPath))
	{
		if (LineIndex >= 0 && LineIndex < Lines.Num())
		{
			if (bChecked)
			{
				Lines[LineIndex].ReplaceInline(TEXT("- [ ]"), TEXT("- [x]"));
			}
			else
			{
				Lines[LineIndex].ReplaceInline(TEXT("- [x]"), TEXT("- [ ]"));
			}
			FFileHelper::SaveStringArrayToFile(Lines, *MemoryPath, FFileHelper::EEncodingOptions::ForceUTF8);
			Refresh();
		}
	}
}

void SVcsMemoryLogView::AddNewTask(const FString& InTaskDescription)
{
	FString CleanTask = InTaskDescription.TrimStartAndEnd();
	if (CleanTask.IsEmpty()) return;

	FString MemoryPath = FVcsMemoryLogger::Get().GetMemoryFilePath();
	TArray<FString> Lines;
	if (FFileHelper::LoadFileToStringArray(Lines, *MemoryPath))
	{
		int32 InsertIdx = INDEX_NONE;
		for (int32 i = 0; i < Lines.Num(); ++i)
		{
			if (Lines[i].StartsWith(TEXT("## Open Items")))
			{
				InsertIdx = i + 1;
				break;
			}
		}

		FString NewItemLine = FString::Printf(TEXT("- [ ] %s"), *CleanTask);
		if (InsertIdx != INDEX_NONE && InsertIdx <= Lines.Num())
		{
			Lines.Insert(NewItemLine, InsertIdx);
		}
		else
		{
			Lines.Add(TEXT("\n## Open Items"));
			Lines.Add(NewItemLine);
		}

		FFileHelper::SaveStringArrayToFile(Lines, *MemoryPath, FFileHelper::EEncodingOptions::ForceUTF8);

		if (NewTaskInput.IsValid())
		{
			NewTaskInput->SetText(FText::GetEmpty());
		}

		Refresh();
	}
}

#undef LOCTEXT_NAMESPACE

