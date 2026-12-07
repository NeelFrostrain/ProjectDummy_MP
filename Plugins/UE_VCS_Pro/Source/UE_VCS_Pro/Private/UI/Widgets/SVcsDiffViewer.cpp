// Copyright CyronicStudio. All Rights Reserved.

#include "UI/Widgets/SVcsDiffViewer.h"
#include "Diff/VcsAssetDiffEngine.h"
#include "UI/UEVCSProStyle.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Images/SImage.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Misc/Paths.h"
#include "HAL/PlatformApplicationMisc.h"

#define LOCTEXT_NAMESPACE "SVcsDiffViewer"

namespace VcsDiffViewerHelpers
{
	TSharedRef<SBorder> CreateHunkRibbon(const FString& HunkContent, const FSlateFontInfo& MonoFont, const FSlateFontInfo& GutterFont)
	{
		FString HunkRange = HunkContent;
		FString HunkContext = TEXT("");

		int32 SecondAt = HunkContent.Find(TEXT("@@"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 2);
		if (SecondAt != INDEX_NONE)
		{
			HunkRange = HunkContent.Left(SecondAt + 2);
			HunkContext = HunkContent.RightChop(SecondAt + 2).TrimStart();
		}

		return SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.022f, 0.032f, 0.048f, 1.0f))
			.Padding(FMargin(0.0f, 1.0f))
			[
				SNew(SHorizontalBox)
				// 1. Accent Left Strip (3px Selection Color)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(3.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
						.BorderBackgroundColor(FLinearColor(0.15f, 0.50f, 0.95f, 1.0f))
					]
				]
				// 2. Gutter
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.014f, 0.014f, 0.016f, 1.0f))
					.Padding(FMargin(4.0f, 2.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBox)
							.WidthOverride(102.0f)
							.HAlign(HAlign_Center)
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("···")))
								.Font(GutterFont)
								.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(2.0f, 0.0f)
						[
							SNew(SBox)
							.WidthOverride(1.0f)
							[
								SNew(SBorder)
								.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
								.BorderBackgroundColor(FLinearColor(0.045f, 0.045f, 0.050f, 1.0f))
							]
						]
					]
				]
				// 3. Hunk Info & Function Context
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.Padding(8.0f, 3.0f, 6.0f, 3.0f)
				.VAlign(VAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(STextBlock)
						.Text(FText::FromString(HunkRange))
						.Font(FCoreStyle::GetDefaultFontStyle("MonoBold", 8))
						.ColorAndOpacity(FLinearColor(0.40f, 0.70f, 1.0f, 1.0f))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(12.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(FText::FromString(HunkContext))
						.Font(MonoFont)
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
				]
			];
	}

	TSharedRef<SWidget> CreateUnifiedRow(const FVcsDiffLine& Line, const FSlateFontInfo& MonoFont, const FSlateFontInfo& GutterFont, bool bWrap)
	{
		FLinearColor RowBgColor = FLinearColor::Transparent;
		FLinearColor LeftStripColor = FLinearColor::Transparent;
		FSlateColor TextColor = FSlateColor::UseForeground();
		FLinearColor MarkerColor = FLinearColor::Transparent;
		FSlateColor OldNumColor = FSlateColor::UseSubduedForeground();
		FSlateColor NewNumColor = FSlateColor::UseSubduedForeground();

		FString OldNumStr = Line.OldLineNumber > 0 ? FString::Printf(TEXT("%d"), Line.OldLineNumber) : TEXT("");
		FString NewNumStr = Line.NewLineNumber > 0 ? FString::Printf(TEXT("%d"), Line.NewLineNumber) : TEXT("");
		FString Glyph = TEXT(" ");

		if (Line.LineType == EVcsDiffLineType::Added)
		{
			RowBgColor = FLinearColor(0.005f, 0.038f, 0.015f, 0.75f);
			LeftStripColor = FLinearColor(0.18f, 0.75f, 0.35f, 1.0f);
			MarkerColor = FLinearColor(0.30f, 0.80f, 0.45f, 1.0f);
			NewNumColor = FSlateColor(FLinearColor(0.30f, 0.80f, 0.45f, 1.0f));
			Glyph = TEXT("+");
		}
		else if (Line.LineType == EVcsDiffLineType::Removed)
		{
			RowBgColor = FLinearColor(0.048f, 0.008f, 0.010f, 0.75f);
			LeftStripColor = FLinearColor(0.90f, 0.25f, 0.25f, 1.0f);
			MarkerColor = FLinearColor(0.92f, 0.38f, 0.38f, 1.0f);
			OldNumColor = FSlateColor(FLinearColor(0.92f, 0.38f, 0.38f, 1.0f));
			Glyph = TEXT("-");
		}

		return SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(RowBgColor)
			.Padding(FMargin(0.0f, 1.0f))
			[
				SNew(SHorizontalBox)
				// 1. Accent Left Color Strip (3px)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(3.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
						.BorderBackgroundColor(LeftStripColor)
					]
				]
				// 2. Gutter Container (Old # | New # | Glyph | Vertical Divider)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.014f, 0.014f, 0.016f, 1.0f))
					.Padding(FMargin(4.0f, 1.0f))
					[
						SNew(SHorizontalBox)
						// Old Line #
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBox)
							.WidthOverride(40.0f)
							.HAlign(HAlign_Right)
							.Padding(0.0f, 0.0f, 4.0f, 0.0f)
							[
								SNew(STextBlock)
								.Text(FText::FromString(OldNumStr))
								.Font(GutterFont)
								.Justification(ETextJustify::Right)
								.ColorAndOpacity(OldNumColor)
							]
						]
						// New Line #
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBox)
							.WidthOverride(40.0f)
							.HAlign(HAlign_Right)
							.Padding(0.0f, 0.0f, 4.0f, 0.0f)
							[
								SNew(STextBlock)
								.Text(FText::FromString(NewNumStr))
								.Font(GutterFont)
								.Justification(ETextJustify::Right)
								.ColorAndOpacity(NewNumColor)
							]
						]
						// Prefix Glyph (+ / - / blank)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBox)
							.WidthOverride(22.0f)
							.HAlign(HAlign_Center)
							[
								SNew(STextBlock)
								.Text(FText::FromString(Glyph))
								.Font(MonoFont)
								.Justification(ETextJustify::Center)
								.ColorAndOpacity(MarkerColor)
							]
						]
						// Gutter Right Divider Line
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(2.0f, 0.0f, 2.0f, 0.0f)
						[
							SNew(SBox)
							.WidthOverride(1.0f)
							[
								SNew(SBorder)
								.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
								.BorderBackgroundColor(FLinearColor(0.045f, 0.045f, 0.050f, 1.0f))
							]
						]
					]
				]
				// 3. Line Code Content
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.Padding(8.0f, 2.0f, 6.0f, 2.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(Line.Content))
					.Font(MonoFont)
					.ColorAndOpacity(TextColor)
					.AutoWrapText(bWrap)
				]
			];
	}

	TSharedRef<SWidget> CreateSplitCell(bool bHasContent, int32 LineNumber, const FString& Glyph, const FString& Content, const FLinearColor& BgColor, const FLinearColor& AccentColor, const FSlateColor& TextColor, const FSlateFontInfo& MonoFont, const FSlateFontInfo& GutterFont, bool bWrap)
	{
		FString NumStr = (bHasContent && LineNumber > 0) ? FString::Printf(TEXT("%d"), LineNumber) : TEXT("");
		FSlateColor GutterNumColor = bHasContent ? FSlateColor(AccentColor) : FSlateColor::UseSubduedForeground();

		return SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(BgColor)
			.Padding(FMargin(0.0f, 1.0f))
			[
				SNew(SHorizontalBox)
				// Gutter
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.014f, 0.014f, 0.016f, 1.0f))
					.Padding(FMargin(4.0f, 1.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBox)
							.WidthOverride(42.0f)
							.HAlign(HAlign_Right)
							.Padding(0.0f, 0.0f, 4.0f, 0.0f)
							[
								SNew(STextBlock)
								.Text(FText::FromString(NumStr))
								.Font(GutterFont)
								.Justification(ETextJustify::Right)
								.ColorAndOpacity(GutterNumColor)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBox)
							.WidthOverride(16.0f)
							.HAlign(HAlign_Center)
							[
								SNew(STextBlock)
								.Text(FText::FromString(Glyph))
								.Font(MonoFont)
								.ColorAndOpacity(AccentColor)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(2.0f, 0.0f)
						[
							SNew(SBox)
							.WidthOverride(1.0f)
							[
								SNew(SBorder)
								.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
								.BorderBackgroundColor(FLinearColor(0.045f, 0.045f, 0.050f, 1.0f))
							]
						]
					]
				]
				// Content
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.Padding(8.0f, 2.0f, 6.0f, 2.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(Content))
					.Font(MonoFont)
					.ColorAndOpacity(bHasContent ? TextColor : FSlateColor(FLinearColor::Transparent))
					.AutoWrapText(bWrap)
				]
			];
	}
}

void SVcsDiffViewer::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(0.0f)
		[
			SNew(SVerticalBox)
			// Header Toolbar
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SAssignNew(HeaderToolbarBox, SVerticalBox)
			]
			// Diff Content Solid Dark Scroll Area
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(0.016f, 0.016f, 0.018f, 1.0f))
				.Padding(0.0f)
				[
					SAssignNew(DiffScrollBox, SScrollBox)
					.Orientation(Orient_Vertical)
					+ SScrollBox::Slot()
					[
						SAssignNew(DiffContentBox, SVerticalBox)
					]
				]
			]
		]
	];

	Clear();
}

void SVcsDiffViewer::Clear()
{
	HunkHeaderWidgets.Empty();
	CurrentHunkIndex = 0;

	if (HeaderToolbarBox.IsValid())
	{
		HeaderToolbarBox->ClearChildren();
	}

	if (DiffContentBox.IsValid())
	{
		DiffContentBox->ClearChildren();
		DiffContentBox->AddSlot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.Padding(60.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 10.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.Info"))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("NoDiffTitle", "No File Selected"))
					.Font(FAppStyle::GetFontStyle("BoldFont"))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("NoDiffSelected", "Select a modified file from the changelist on the left to inspect its diff."))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Font(FAppStyle::GetFontStyle("SmallFont"))
				]
			];
	}
}

void SVcsDiffViewer::SetDiff(const FVcsDiffResult& InDiff)
{
	CurrentDiff = InDiff;

	if (CurrentDiff.DiffLines.Num() == 0 && !CurrentDiff.RawDiffText.IsEmpty() && !CurrentDiff.bIsBinary)
	{
		ParseRawDiff(CurrentDiff.RawDiffText, CurrentDiff.DiffLines);
	}

	BuildHeaderToolbar();

	if (DiffContentBox.IsValid())
	{
		DiffContentBox->ClearChildren();

		if (CurrentDiff.bIsBinary)
		{
			BuildBinaryDiffView();
		}
		else
		{
			BuildTextDiffView();
		}
	}
}

void SVcsDiffViewer::ParseRawDiff(const FString& RawDiff, TArray<FVcsDiffLine>& OutLines)
{
	OutLines.Empty();
	TArray<FString> Lines;
	RawDiff.ParseIntoArrayLines(Lines, false);

	int32 OldLine = 0;
	int32 NewLine = 0;
	bool bInHunk = false;

	for (const FString& Line : Lines)
	{
		if (Line.StartsWith(TEXT("diff --git")) ||
			Line.StartsWith(TEXT("index ")) ||
			Line.StartsWith(TEXT("--- ")) ||
			Line.StartsWith(TEXT("+++ ")) ||
			Line.StartsWith(TEXT("old mode ")) ||
			Line.StartsWith(TEXT("new mode ")) ||
			Line.StartsWith(TEXT("deleted file mode ")) ||
			Line.StartsWith(TEXT("new file mode ")) ||
			Line.StartsWith(TEXT("similarity index ")) ||
			Line.StartsWith(TEXT("rename from ")) ||
			Line.StartsWith(TEXT("rename to ")) ||
			Line.StartsWith(TEXT("Binary files ")))
		{
			continue;
		}

		if (Line.StartsWith(TEXT("@@")))
		{
			bInHunk = true;
			FVcsDiffLine DiffLine;
			DiffLine.LineType = EVcsDiffLineType::Header;
			DiffLine.Content = Line;

			int32 SecondAt = Line.Find(TEXT("@@"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 2);
			if (SecondAt != INDEX_NONE)
			{
				FString HunkInfo = Line.Mid(2, SecondAt - 2).TrimStartAndEnd();
				int32 MinusIdx = HunkInfo.Find(TEXT("-"));
				int32 PlusIdx = HunkInfo.Find(TEXT("+"));

				if (MinusIdx != INDEX_NONE)
				{
					FString OldPart = HunkInfo.Mid(MinusIdx + 1);
					int32 SpaceIdx = OldPart.Find(TEXT(" "));
					if (SpaceIdx != INDEX_NONE) OldPart = OldPart.Left(SpaceIdx);
					int32 CommaIdx = OldPart.Find(TEXT(","));
					FString OldStartStr = (CommaIdx != INDEX_NONE) ? OldPart.Left(CommaIdx) : OldPart;
					OldLine = FCString::Atoi(*OldStartStr);
				}

				if (PlusIdx != INDEX_NONE)
				{
					FString NewPart = HunkInfo.Mid(PlusIdx + 1);
					int32 SpaceIdx = NewPart.Find(TEXT(" "));
					if (SpaceIdx != INDEX_NONE) NewPart = NewPart.Left(SpaceIdx);
					int32 CommaIdx = NewPart.Find(TEXT(","));
					FString NewStartStr = (CommaIdx != INDEX_NONE) ? NewPart.Left(CommaIdx) : NewPart;
					NewLine = FCString::Atoi(*NewStartStr);
				}
			}

			OutLines.Add(DiffLine);
		}
		else if (bInHunk)
		{
			if (Line.StartsWith(TEXT("+")))
			{
				FVcsDiffLine DiffLine;
				DiffLine.LineType = EVcsDiffLineType::Added;
				DiffLine.NewLineNumber = NewLine++;
				DiffLine.OldLineNumber = -1;
				DiffLine.Content = Line.RightChop(1);
				OutLines.Add(DiffLine);
			}
			else if (Line.StartsWith(TEXT("-")))
			{
				FVcsDiffLine DiffLine;
				DiffLine.LineType = EVcsDiffLineType::Removed;
				DiffLine.OldLineNumber = OldLine++;
				DiffLine.NewLineNumber = -1;
				DiffLine.Content = Line.RightChop(1);
				OutLines.Add(DiffLine);
			}
			else if (Line.StartsWith(TEXT("\\ No newline at end of file")))
			{
				continue;
			}
			else
			{
				FVcsDiffLine DiffLine;
				DiffLine.LineType = EVcsDiffLineType::Unchanged;
				DiffLine.OldLineNumber = OldLine++;
				DiffLine.NewLineNumber = NewLine++;
				DiffLine.Content = Line.StartsWith(TEXT(" ")) ? Line.RightChop(1) : Line;
				OutLines.Add(DiffLine);
			}
		}
	}
}

FLinearColor SVcsDiffViewer::GetExtensionPillColor(const FString& InExt) const
{
	FString Upper = InExt.ToUpper();
	if (Upper == TEXT("CPP") || Upper == TEXT("C") || Upper == TEXT("CC"))
	{
		return FLinearColor(0.12f, 0.28f, 0.55f, 0.90f);
	}
	if (Upper == TEXT("H") || Upper == TEXT("HPP") || Upper == TEXT("INL"))
	{
		return FLinearColor(0.10f, 0.40f, 0.50f, 0.90f);
	}
	if (Upper == TEXT("CS"))
	{
		return FLinearColor(0.25f, 0.18f, 0.55f, 0.90f);
	}
	if (Upper == TEXT("UASSET") || Upper == TEXT("UMAP"))
	{
		return FLinearColor(0.55f, 0.32f, 0.08f, 0.90f);
	}
	if (Upper == TEXT("JSON") || Upper == TEXT("INI") || Upper == TEXT("CONFIG"))
	{
		return FLinearColor(0.45f, 0.38f, 0.08f, 0.90f);
	}
	if (Upper == TEXT("HLSL") || Upper == TEXT("USH") || Upper == TEXT("USF"))
	{
		return FLinearColor(0.40f, 0.12f, 0.55f, 0.90f);
	}
	if (Upper == TEXT("PY"))
	{
		return FLinearColor(0.12f, 0.38f, 0.48f, 0.90f);
	}
	return FLinearColor(0.20f, 0.22f, 0.26f, 0.90f);
}

void SVcsDiffViewer::BuildHeaderToolbar()
{
	if (!HeaderToolbarBox.IsValid()) return;
	HeaderToolbarBox->ClearChildren();

	if (CurrentDiff.FilePath.IsEmpty()) return;

	int32 AddedCount = 0;
	int32 RemovedCount = 0;
	for (const auto& Line : CurrentDiff.DiffLines)
	{
		if (Line.LineType == EVcsDiffLineType::Added) AddedCount++;
		else if (Line.LineType == EVcsDiffLineType::Removed) RemovedCount++;
	}

	FString FileName = FPaths::GetCleanFilename(CurrentDiff.FilePath);
	FString Directory = FPaths::GetPath(CurrentDiff.FilePath);
	FString Ext = FPaths::GetExtension(CurrentDiff.FilePath).ToUpper();
	FString TargetPath = CurrentDiff.FilePath;
	FLinearColor ExtColor = GetExtensionPillColor(Ext);

	// Shorten directory path for clean display without toolbar overflow
	FString DisplayDirectory = Directory;
	FString ProjectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	if (DisplayDirectory.StartsWith(ProjectDir))
	{
		DisplayDirectory = DisplayDirectory.RightChop(ProjectDir.Len());
	}
	else if (DisplayDirectory.Contains(TEXT("/Plugins/")))
	{
		int32 Pos = DisplayDirectory.Find(TEXT("/Plugins/"));
		DisplayDirectory = DisplayDirectory.RightChop(Pos + 1);
	}
	else if (DisplayDirectory.Contains(TEXT("/Source/")))
	{
		int32 Pos = DisplayDirectory.Find(TEXT("/Source/"));
		DisplayDirectory = DisplayDirectory.RightChop(Pos + 1);
	}
	DisplayDirectory.RemoveFromStart(TEXT("/"));

	HeaderToolbarBox->AddSlot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.018f, 0.018f, 0.022f, 1.0f))
			.Padding(FMargin(10.0f, 4.0f))
			[
				SNew(SHorizontalBox)
				// File Icon
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("SourceControl.Actions.Diff"))
					.ColorAndOpacity(FLinearColor(0.35f, 0.70f, 1.0f, 1.0f))
				]
				// File Name
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(FileName))
					.Font(FAppStyle::GetFontStyle("NormalFontBold"))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
				// Extension Pill Badge
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(6.0f, 0.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(ExtColor)
					.Padding(FMargin(6.0f, 1.5f))
					[
						SNew(STextBlock)
						.Text(FText::FromString(Ext.IsEmpty() ? TEXT("FILE") : Ext))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
						.ColorAndOpacity(FLinearColor::White)
					]
				]
				// Directory Path (Capped width with clipping to prevent button overflow)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f)
				[
					SNew(SBox)
					.MaxDesiredWidth(220.0f)
					.Clipping(EWidgetClipping::ClipToBounds)
					[
						SNew(STextBlock)
						.Text(FText::FromString(DisplayDirectory))
						.Font(FAppStyle::GetFontStyle("SmallFont"))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
						.ToolTipText(FText::FromString(TargetPath))
					]
				]
				// Stats Badges (+added / -removed)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(8.0f, 0.0f)
				[
					SNew(SHorizontalBox)
					.Visibility(CurrentDiff.bIsBinary ? EVisibility::Collapsed : EVisibility::Visible)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(2.0f, 0.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
						.BorderBackgroundColor(FLinearColor(0.08f, 0.32f, 0.15f, 0.90f))
						.Padding(FMargin(6.0f, 1.5f))
						[
							SNew(STextBlock)
							.Text(FText::FromString(FString::Printf(TEXT("+%d"), AddedCount)))
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
							.ColorAndOpacity(FLinearColor(0.85f, 1.0f, 0.85f, 1.0f))
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(2.0f, 0.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
						.BorderBackgroundColor(FLinearColor(0.42f, 0.08f, 0.08f, 0.90f))
						.Padding(FMargin(6.0f, 1.5f))
						[
							SNew(STextBlock)
							.Text(FText::FromString(FString::Printf(TEXT("-%d"), RemovedCount)))
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
							.ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.85f, 1.0f))
						]
					]
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNullWidget::NullWidget
				]
				// Hunk Navigation: Prev Change (▲) & Next Change (▼) Group
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f)
				[
					SNew(SBorder)
					.Visibility(CurrentDiff.bIsBinary ? EVisibility::Collapsed : EVisibility::Visible)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.024f, 0.025f, 0.030f, 1.0f))
					.Padding(FMargin(1.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SButton)
							.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
							.ContentPadding(FMargin(6.0f, 3.0f))
							.ToolTipText(LOCTEXT("PrevHunkTooltip", "Jump to Previous Change (▲)"))
							.OnClicked_Lambda([this]()
							{
								NavigateHunk(-1);
								return FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("▲")))
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
								.ColorAndOpacity(FSlateColor::UseForeground())
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBox)
							.WidthOverride(1.0f)
							[
								SNew(SBorder)
								.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
								.BorderBackgroundColor(FLinearColor(0.055f, 0.055f, 0.065f, 1.0f))
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SButton)
							.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
							.ContentPadding(FMargin(6.0f, 3.0f))
							.ToolTipText(LOCTEXT("NextHunkTooltip", "Jump to Next Change (▼)"))
							.OnClicked_Lambda([this]()
							{
								NavigateHunk(1);
								return FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("▼")))
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
								.ColorAndOpacity(FSlateColor::UseForeground())
							]
						]
					]
				]
				// View Mode Segmented Switcher (Unified vs Split)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(6.0f, 0.0f)
				[
					SNew(SBorder)
					.Visibility(CurrentDiff.bIsBinary ? EVisibility::Collapsed : EVisibility::Visible)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.012f, 0.012f, 0.015f, 1.0f))
					.Padding(FMargin(1.5f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBorder)
							.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
							.BorderBackgroundColor_Lambda([this]()
							{
								return ViewMode == EVcsDiffViewMode::Unified ? FLinearColor(0.14f, 0.18f, 0.24f, 1.0f) : FLinearColor::Transparent;
							})
							.Padding(0.0f)
							[
								SNew(SButton)
								.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
								.ContentPadding(FMargin(9.0f, 3.0f))
								.OnClicked_Lambda([this]()
								{
									if (ViewMode != EVcsDiffViewMode::Unified)
									{
										ViewMode = EVcsDiffViewMode::Unified;
										BuildTextDiffView();
									}
									return FReply::Handled();
								})
								[
									SNew(STextBlock)
									.Text(LOCTEXT("UnifiedView", "Unified"))
									.Font(FAppStyle::GetFontStyle("SmallFontBold"))
									.ColorAndOpacity_Lambda([this]() -> FSlateColor
									{
										return ViewMode == EVcsDiffViewMode::Unified ? FSlateColor(FLinearColor::White) : FSlateColor::UseSubduedForeground();
									})
								]
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBorder)
							.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
							.BorderBackgroundColor_Lambda([this]()
							{
								return ViewMode == EVcsDiffViewMode::Split ? FLinearColor(0.14f, 0.18f, 0.24f, 1.0f) : FLinearColor::Transparent;
							})
							.Padding(0.0f)
							[
								SNew(SButton)
								.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
								.ContentPadding(FMargin(9.0f, 3.0f))
								.OnClicked_Lambda([this]()
								{
									if (ViewMode != EVcsDiffViewMode::Split)
									{
										ViewMode = EVcsDiffViewMode::Split;
										BuildTextDiffView();
									}
									return FReply::Handled();
								})
								[
									SNew(STextBlock)
									.Text(LOCTEXT("SplitView", "Split"))
									.Font(FAppStyle::GetFontStyle("SmallFontBold"))
									.ColorAndOpacity_Lambda([this]() -> FSlateColor
									{
										return ViewMode == EVcsDiffViewMode::Split ? FSlateColor(FLinearColor::White) : FSlateColor::UseSubduedForeground();
									})
								]
							]
						]
					]
				]
				// Copy Path Button
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.024f, 0.025f, 0.030f, 1.0f))
					.Padding(FMargin(1.0f))
					[
						SNew(SButton)
						.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(5.0f, 3.0f))
						.ToolTipText(LOCTEXT("CopyPathTooltip", "Copy file path to clipboard"))
						.OnClicked_Lambda([TargetPath]()
						{
							FPlatformApplicationMisc::ClipboardCopy(*TargetPath);
							return FReply::Handled();
						})
						[
							SNew(SImage)
							.Image(FAppStyle::GetBrush("GenericCommands.Copy"))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
						]
					]
				]
				// Visual Diff Action Button (for binary / uasset / umap)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(6.0f, 0.0f)
				[
					SNew(SBorder)
					.Visibility(CurrentDiff.bIsBinary ? EVisibility::Visible : EVisibility::Collapsed)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.12f, 0.28f, 0.50f, 0.90f))
					.Padding(FMargin(1.0f))
					[
						SNew(SButton)
						.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(10.0f, 3.0f))
						.ToolTipText(LOCTEXT("LaunchVisualDiffTooltip", "Launch Unreal Engine's visual asset diff tool"))
						.OnClicked_Lambda([TargetPath]()
						{
							FVcsAssetDiffEngine::LaunchVisualDiff(TargetPath);
							return FReply::Handled();
						})
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(0.0f, 0.0f, 5.0f, 0.0f)
							[
								SNew(SImage)
								.Image(FAppStyle::GetBrush("SourceControl.Actions.Diff"))
								.ColorAndOpacity(FLinearColor::White)
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(LOCTEXT("VisualDiffBtn", "Visual Diff"))
								.Font(FAppStyle::GetFontStyle("SmallFontBold"))
								.ColorAndOpacity(FLinearColor::White)
							]
						]
					]
				]
				// Wrap Lines Toggle
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(6.0f, 0.0f, 2.0f, 0.0f)
				[
					SNew(SCheckBox)
					.Visibility(CurrentDiff.bIsBinary ? EVisibility::Collapsed : EVisibility::Visible)
					.IsChecked_Lambda([this]() { return bWrapLines ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
					{
						bWrapLines = (NewState == ECheckBoxState::Checked);
						BuildTextDiffView();
					})
					[
						SNew(STextBlock)
						.Text(LOCTEXT("WrapLinesToggle", "Wrap"))
						.Font(FAppStyle::GetFontStyle("SmallFont"))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
				]
			]
		];

	// Bottom border accent line below toolbar
	HeaderToolbarBox->AddSlot()
		.AutoHeight()
		[
			SNew(SBox)
			.HeightOverride(1.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(0.045f, 0.045f, 0.052f, 1.0f))
			]
		];
}

void SVcsDiffViewer::BuildTextDiffView()
{
	if (!DiffContentBox.IsValid()) return;
	DiffContentBox->ClearChildren();

	if (CurrentDiff.DiffLines.Num() == 0)
	{
		DiffContentBox->AddSlot()
			.Padding(40.0f)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.Info"))
					.ColorAndOpacity(FLinearColor(0.4f, 0.7f, 1.0f, 0.8f))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("NoTextDiff", "No differences detected between working copy and HEAD."))
					.Font(FAppStyle::GetFontStyle("NormalFont"))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			];
		return;
	}

	if (ViewMode == EVcsDiffViewMode::Split)
	{
		BuildSplitDiffView();
	}
	else
	{
		BuildUnifiedDiffView();
	}
}

void SVcsDiffViewer::BuildUnifiedDiffView()
{
	HunkHeaderWidgets.Empty();
	CurrentHunkIndex = 0;

	FSlateFontInfo MonoFont = FCoreStyle::GetDefaultFontStyle("Mono", 9);
	FSlateFontInfo GutterFont = FCoreStyle::GetDefaultFontStyle("Mono", 8);

	for (const FVcsDiffLine& Line : CurrentDiff.DiffLines)
	{
		if (Line.LineType == EVcsDiffLineType::Header)
		{
			TSharedRef<SBorder> HunkWidget = VcsDiffViewerHelpers::CreateHunkRibbon(Line.Content, MonoFont, GutterFont);
			DiffContentBox->AddSlot()
				.AutoHeight()
				[
					HunkWidget
				];

			HunkHeaderWidgets.Add(HunkWidget);
		}
		else
		{
			TSharedRef<SWidget> RowWidget = VcsDiffViewerHelpers::CreateUnifiedRow(Line, MonoFont, GutterFont, bWrapLines);
			DiffContentBox->AddSlot()
				.AutoHeight()
				[
					RowWidget
				];
		}
	}
}

void SVcsDiffViewer::BuildSplitDiffView()
{
	HunkHeaderWidgets.Empty();
	CurrentHunkIndex = 0;

	FSlateFontInfo MonoFont = FCoreStyle::GetDefaultFontStyle("Mono", 9);
	FSlateFontInfo GutterFont = FCoreStyle::GetDefaultFontStyle("Mono", 8);

	// Split View Column Header
	DiffContentBox->AddSlot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Brushes.Header"))
			.Padding(FMargin(0.0f, 4.0f))
			[
				SNew(SHorizontalBox)
				// Left Panel Column Title (HEAD / Original)
				+ SHorizontalBox::Slot()
				.FillWidth(0.5f)
				.Padding(12.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(SImage)
						.Image(FAppStyle::GetBrush("SourceControl.Actions.Diff"))
						.ColorAndOpacity(FLinearColor(0.9f, 0.45f, 0.45f, 0.8f))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("LeftSplitTitle", "HEAD (Original)"))
						.Font(FAppStyle::GetFontStyle("SmallFontBold"))
						.ColorAndOpacity(FSlateColor::UseForeground())
					]
				]
				// Middle Divider
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(1.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
					]
				]
				// Right Panel Column Title (Working Copy / Modified)
				+ SHorizontalBox::Slot()
				.FillWidth(0.5f)
				.Padding(12.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(SImage)
						.Image(FAppStyle::GetBrush("SourceControl.Actions.Diff"))
						.ColorAndOpacity(FLinearColor(0.45f, 0.9f, 0.55f, 0.8f))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("RightSplitTitle", "Working Tree (Modified)"))
						.Font(FAppStyle::GetFontStyle("SmallFontBold"))
						.ColorAndOpacity(FSlateColor::UseForeground())
					]
				]
			]
		];

	int32 LineIdx = 0;
	const int32 NumLines = CurrentDiff.DiffLines.Num();

	while (LineIdx < NumLines)
	{
		const FVcsDiffLine& Line = CurrentDiff.DiffLines[LineIdx];

		if (Line.LineType == EVcsDiffLineType::Header)
		{
			TSharedRef<SBorder> HunkWidget = VcsDiffViewerHelpers::CreateHunkRibbon(Line.Content, MonoFont, GutterFont);
			DiffContentBox->AddSlot()
				.AutoHeight()
				[
					HunkWidget
				];

			HunkHeaderWidgets.Add(HunkWidget);
			LineIdx++;
		}
		else if (Line.LineType == EVcsDiffLineType::Unchanged)
		{
			TSharedRef<SWidget> LeftWidget = VcsDiffViewerHelpers::CreateSplitCell(
				true,
				Line.OldLineNumber,
				TEXT(" "),
				Line.Content,
				FLinearColor::Transparent,
				FSlateColor::UseSubduedForeground().GetSpecifiedColor(),
				FSlateColor::UseForeground(),
				MonoFont, GutterFont, bWrapLines
			);

			TSharedRef<SWidget> RightWidget = VcsDiffViewerHelpers::CreateSplitCell(
				true,
				Line.NewLineNumber,
				TEXT(" "),
				Line.Content,
				FLinearColor::Transparent,
				FSlateColor::UseSubduedForeground().GetSpecifiedColor(),
				FSlateColor::UseForeground(),
				MonoFont, GutterFont, bWrapLines
			);

			DiffContentBox->AddSlot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(0.5f)
					[
						LeftWidget
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SBox)
						.WidthOverride(1.0f)
						[
							SNew(SBorder)
							.BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(0.5f)
					[
						RightWidget
					]
				];

			LineIdx++;
		}
		else
		{
			TArray<FVcsDiffLine> RemovedBlock;
			TArray<FVcsDiffLine> AddedBlock;

			while (LineIdx < NumLines && CurrentDiff.DiffLines[LineIdx].LineType == EVcsDiffLineType::Removed)
			{
				RemovedBlock.Add(CurrentDiff.DiffLines[LineIdx]);
				LineIdx++;
			}
			while (LineIdx < NumLines && CurrentDiff.DiffLines[LineIdx].LineType == EVcsDiffLineType::Added)
			{
				AddedBlock.Add(CurrentDiff.DiffLines[LineIdx]);
				LineIdx++;
			}

			int32 MaxCount = FMath::Max(RemovedBlock.Num(), AddedBlock.Num());
			for (int32 PairIdx = 0; PairIdx < MaxCount; ++PairIdx)
			{
				bool bHasLeft = PairIdx < RemovedBlock.Num();
				bool bHasRight = PairIdx < AddedBlock.Num();

				TSharedRef<SWidget> LeftWidget = VcsDiffViewerHelpers::CreateSplitCell(
					bHasLeft,
					bHasLeft ? RemovedBlock[PairIdx].OldLineNumber : -1,
					bHasLeft ? TEXT("-") : TEXT(" "),
					bHasLeft ? RemovedBlock[PairIdx].Content : TEXT(""),
					bHasLeft ? FLinearColor(0.45f, 0.05f, 0.05f, 0.16f) : FLinearColor::Transparent,
					FLinearColor(0.92f, 0.38f, 0.38f, 1.0f),
					FSlateColor::UseForeground(),
					MonoFont, GutterFont, bWrapLines
				);

				TSharedRef<SWidget> RightWidget = VcsDiffViewerHelpers::CreateSplitCell(
					bHasRight,
					bHasRight ? AddedBlock[PairIdx].NewLineNumber : -1,
					bHasRight ? TEXT("+") : TEXT(" "),
					bHasRight ? AddedBlock[PairIdx].Content : TEXT(""),
					bHasRight ? FLinearColor(0.04f, 0.30f, 0.10f, 0.16f) : FLinearColor::Transparent,
					FLinearColor(0.30f, 0.80f, 0.45f, 1.0f),
					FSlateColor::UseForeground(),
					MonoFont, GutterFont, bWrapLines
				);

				DiffContentBox->AddSlot()
					.AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(0.5f)
						[
							LeftWidget
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBox)
							.WidthOverride(1.0f)
							[
								SNew(SBorder)
								.BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
							]
						]
						+ SHorizontalBox::Slot()
						.FillWidth(0.5f)
						[
							RightWidget
						]
					];
			}
		}
	}
}

void SVcsDiffViewer::NavigateHunk(int32 Direction)
{
	if (HunkHeaderWidgets.Num() == 0 || !DiffScrollBox.IsValid()) return;

	CurrentHunkIndex = FMath::Clamp(CurrentHunkIndex + Direction, 0, HunkHeaderWidgets.Num() - 1);
	if (HunkHeaderWidgets.IsValidIndex(CurrentHunkIndex) && HunkHeaderWidgets[CurrentHunkIndex].IsValid())
	{
		DiffScrollBox->ScrollDescendantIntoView(HunkHeaderWidgets[CurrentHunkIndex], true);
	}
}

void SVcsDiffViewer::BuildBinaryDiffView()
{
	FString TargetPath = CurrentDiff.FilePath;
	FString Ext = FPaths::GetExtension(TargetPath).ToLower();
	bool bIsMap = (Ext == TEXT("umap"));

	if (bIsMap)
	{
		TArray<FVcsLevelActorSummary> Actors = FVcsAssetDiffEngine::InspectLevelActors(TargetPath);
		if (Actors.Num() > 0)
		{
			DiffContentBox->AddSlot()
				.AutoHeight()
				.Padding(12.0f, 8.0f, 12.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(FString::Printf(TEXT("Level Actors (%d):"), Actors.Num())))
					.Font(FAppStyle::GetFontStyle("BoldFont"))
				];

			for (int32 i = 0; i < FMath::Min(Actors.Num(), 30); ++i)
			{
				const auto& Act = Actors[i];
				DiffContentBox->AddSlot()
					.AutoHeight()
					.Padding(12.0f, 2.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
						.Padding(FMargin(8.0f, 4.0f))
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(FText::FromString(Act.ActorName))
								.Font(FAppStyle::GetFontStyle("SmallFontBold"))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(8.0f, 0.0f)
							[
								SNew(STextBlock)
								.Text(FText::FromString(FString::Printf(TEXT("(%s)"), *Act.ActorClass)))
								.ColorAndOpacity(FSlateColor::UseSubduedForeground())
								.Font(FAppStyle::GetFontStyle("SmallFont"))
							]
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.HAlign(HAlign_Right)
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(FText::FromString(FString::Printf(TEXT("Pos: (%.0f, %.0f, %.0f)  |  %d components"), Act.Location.X, Act.Location.Y, Act.Location.Z, Act.ComponentCount)))
								.ColorAndOpacity(FSlateColor::UseSubduedForeground())
								.Font(FAppStyle::GetFontStyle("SmallFont"))
							]
						]
					];
			}
		}
	}
	else
	{
		DiffContentBox->AddSlot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.Padding(40.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 10.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("SourceControl.Actions.Diff"))
					.ColorAndOpacity(FLinearColor(0.2f, 0.6f, 1.0f, 1.0f))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(FPaths::GetCleanFilename(TargetPath)))
					.Font(FAppStyle::GetFontStyle("BoldFont"))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0f, 0.0f, 0.0f, 16.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("BinaryAssetNotice", "Binary Asset (.uasset)"))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Font(FAppStyle::GetFontStyle("SmallFont"))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.12f, 0.28f, 0.50f, 0.90f))
					.Padding(FMargin(1.0f))
					[
						SNew(SButton)
						.ButtonStyle(&FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(14.0f, 5.0f))
						.OnClicked_Lambda([TargetPath]()
						{
							FVcsAssetDiffEngine::LaunchVisualDiff(TargetPath);
							return FReply::Handled();
						})
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(0.0f, 0.0f, 6.0f, 0.0f)
							[
								SNew(SImage)
								.Image(FAppStyle::GetBrush("SourceControl.Actions.Diff"))
								.ColorAndOpacity(FLinearColor::White)
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(LOCTEXT("LaunchVisualDiffBtn", "Launch Visual Diff Viewer"))
								.Font(FAppStyle::GetFontStyle("BoldFont"))
								.ColorAndOpacity(FLinearColor::White)
							]
						]
					]
				]
			];
	}
}

#undef LOCTEXT_NAMESPACE
