// Copyright CyronicStudio. All Rights Reserved.

#include "UI/UEVCSProStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/SlateTypes.h"
#include "Styling/CoreStyle.h"
#include "Styling/AppStyle.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Framework/Application/SlateApplication.h"

#define LOCTEXT_NAMESPACE "FUEVCSProStyle"

TSharedPtr<FSlateStyleSet> FUEVCSProStyle::StyleInstance = nullptr;

void FUEVCSProStyle::Initialize()
{
	if (!StyleInstance.IsValid())
	{
		StyleInstance = Create();
		FSlateStyleRegistry::RegisterSlateStyle(*StyleInstance);
	}
}

void FUEVCSProStyle::Shutdown()
{
	if (StyleInstance.IsValid())
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*StyleInstance);
		ensure(StyleInstance.IsUnique());
		StyleInstance.Reset();
	}
}

FName FUEVCSProStyle::GetStyleSetName()
{
	static FName StyleSetName(TEXT("UEVCSProStyle"));
	return StyleSetName;
}

const ISlateStyle& FUEVCSProStyle::Get()
{
	return *StyleInstance;
}

void FUEVCSProStyle::ReloadTextures()
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().GetRenderer()->ReloadTextureResources();
	}
}

TSharedRef<FSlateStyleSet> FUEVCSProStyle::Create()
{
	TSharedRef<FSlateStyleSet> Style = MakeShareable(new FSlateStyleSet(GetStyleSetName()));

	TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UE_VCS_Pro"));
	FString ContentDir = Plugin.IsValid() ? Plugin->GetBaseDir() / TEXT("Resources") : FPaths::ProjectPluginsDir() / TEXT("UE_VCS_Pro/Resources");

	Style->SetContentRoot(ContentDir);

	return Style;
}

FLinearColor FUEVCSProStyle::GetStatusColor(EVcsFileStatus Status)
{
	switch (Status)
	{
	case EVcsFileStatus::Added:
		return FLinearColor(0.20f, 0.78f, 0.35f, 1.0f); // Bright green
	case EVcsFileStatus::Modified:
		return FLinearColor(0.96f, 0.65f, 0.15f, 1.0f); // Bright amber/orange
	case EVcsFileStatus::Deleted:
		return FLinearColor(0.95f, 0.28f, 0.28f, 1.0f); // Coral red
	case EVcsFileStatus::Renamed:
		return FLinearColor(0.38f, 0.68f, 0.98f, 1.0f); // Sky blue
	case EVcsFileStatus::Conflicted:
		return FLinearColor(1.0f, 0.20f, 0.20f, 1.0f); // Intense red
	case EVcsFileStatus::LockedByOther:
		return FLinearColor(1.0f, 0.78f, 0.18f, 1.0f); // Gold / amber
	case EVcsFileStatus::Untracked:
		return FLinearColor(0.65f, 0.65f, 0.72f, 1.0f); // Muted silver
	default:
		return FLinearColor(0.60f, 0.60f, 0.60f, 1.0f);
	}
}

FLinearColor FUEVCSProStyle::GetStatusBgColor(EVcsFileStatus Status)
{
	switch (Status)
	{
	case EVcsFileStatus::Added:
		return FLinearColor(0.08f, 0.28f, 0.14f, 0.75f);
	case EVcsFileStatus::Modified:
		return FLinearColor(0.35f, 0.22f, 0.05f, 0.75f);
	case EVcsFileStatus::Deleted:
		return FLinearColor(0.35f, 0.08f, 0.08f, 0.75f);
	case EVcsFileStatus::Renamed:
		return FLinearColor(0.10f, 0.22f, 0.38f, 0.75f);
	case EVcsFileStatus::Conflicted:
		return FLinearColor(0.48f, 0.06f, 0.06f, 0.85f);
	case EVcsFileStatus::LockedByOther:
		return FLinearColor(0.40f, 0.30f, 0.05f, 0.85f);
	case EVcsFileStatus::Untracked:
		return FLinearColor(0.20f, 0.20f, 0.24f, 0.75f);
	default:
		return FLinearColor(0.15f, 0.15f, 0.18f, 0.50f);
	}
}

const FSlateBrush* FUEVCSProStyle::GetStatusIconBrush(EVcsFileStatus Status)
{
	switch (Status)
	{
	case EVcsFileStatus::Added:
		return FAppStyle::GetBrush("Icons.Plus");
	case EVcsFileStatus::Modified:
		return FAppStyle::GetBrush("Icons.Edit");
	case EVcsFileStatus::Deleted:
		return FAppStyle::GetBrush("Icons.Delete");
	case EVcsFileStatus::Renamed:
		return FAppStyle::GetBrush("Icons.ArrowRight");
	case EVcsFileStatus::Conflicted:
		return FAppStyle::GetBrush("Icons.Warning");
	case EVcsFileStatus::LockedByOther:
		return FAppStyle::GetBrush("Icons.Lock");
	case EVcsFileStatus::Untracked:
		return FAppStyle::GetBrush("Icons.Help");
	default:
		return FAppStyle::GetBrush("Icons.Info");
	}
}

FString FUEVCSProStyle::GetStatusGlyph(EVcsFileStatus Status)
{
	switch (Status)
	{
	case EVcsFileStatus::Added:
		return TEXT("+");
	case EVcsFileStatus::Modified:
		return TEXT("●");
	case EVcsFileStatus::Deleted:
		return TEXT("✕");
	case EVcsFileStatus::Renamed:
		return TEXT("➔");
	case EVcsFileStatus::Conflicted:
		return TEXT("⚠");
	case EVcsFileStatus::LockedByOther:
		return TEXT("🔒");
	case EVcsFileStatus::Untracked:
		return TEXT("?");
	default:
		return TEXT("·");
	}
}

FText FUEVCSProStyle::GetStatusShortCode(EVcsFileStatus Status)
{
	switch (Status)
	{
	case EVcsFileStatus::Added:
		return LOCTEXT("StatusShort_Add", "ADD");
	case EVcsFileStatus::Modified:
		return LOCTEXT("StatusShort_Mod", "MOD");
	case EVcsFileStatus::Deleted:
		return LOCTEXT("StatusShort_Del", "DEL");
	case EVcsFileStatus::Renamed:
		return LOCTEXT("StatusShort_Ren", "REN");
	case EVcsFileStatus::Conflicted:
		return LOCTEXT("StatusShort_Conf", "CONF");
	case EVcsFileStatus::LockedByOther:
		return LOCTEXT("StatusShort_Lock", "LOCK");
	case EVcsFileStatus::Untracked:
		return LOCTEXT("StatusShort_Untracked", "NEW");
	default:
		return LOCTEXT("StatusShort_Unknown", "---");
	}
}

FText FUEVCSProStyle::GetStatusDescription(EVcsFileStatus Status)
{
	switch (Status)
	{
	case EVcsFileStatus::Added:
		return LOCTEXT("StatusDesc_Add", "Added to version control");
	case EVcsFileStatus::Modified:
		return LOCTEXT("StatusDesc_Mod", "Locally modified");
	case EVcsFileStatus::Deleted:
		return LOCTEXT("StatusDesc_Del", "Marked for deletion");
	case EVcsFileStatus::Renamed:
		return LOCTEXT("StatusDesc_Ren", "Moved or renamed");
	case EVcsFileStatus::Conflicted:
		return LOCTEXT("StatusDesc_Conf", "Merge conflict detected — manual resolution required");
	case EVcsFileStatus::LockedByOther:
		return LOCTEXT("StatusDesc_Lock", "Exclusively locked by another team member");
	case EVcsFileStatus::Untracked:
		return LOCTEXT("StatusDesc_Untracked", "Untracked local file");
	default:
		return LOCTEXT("StatusDesc_Unknown", "Unmodified or unknown status");
	}
}

#undef LOCTEXT_NAMESPACE
