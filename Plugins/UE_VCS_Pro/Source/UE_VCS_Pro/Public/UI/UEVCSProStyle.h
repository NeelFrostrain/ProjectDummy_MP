// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateStyle.h"
#include "Core/VcsTypes.h"

/**
 * Slate style, palette, glyph, and icon definitions for UE-VCS-Pro
 */
class UE_VCS_PRO_API FUEVCSProStyle
{
public:
	static void Initialize();
	static void Shutdown();
	static void ReloadTextures();
	static const ISlateStyle& Get();
	static FName GetStyleSetName();

	// Status color and brush helpers
	static FLinearColor GetStatusColor(EVcsFileStatus Status);
	static FLinearColor GetStatusBgColor(EVcsFileStatus Status);
	static const FSlateBrush* GetStatusIconBrush(EVcsFileStatus Status);
	static FString GetStatusGlyph(EVcsFileStatus Status);
	static FText GetStatusShortCode(EVcsFileStatus Status);
	static FText GetStatusDescription(EVcsFileStatus Status);

private:
	static TSharedRef<class FSlateStyleSet> Create();
	static TSharedPtr<class FSlateStyleSet> StyleInstance;
};
