// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Core/VcsTypes.h"
#include "UEVCSProSettings.generated.h"

/**
 * Project settings for UE-VCS-Pro
 */
UCLASS(config = Editor, defaultconfig, meta = (DisplayName = "UE-VCS-Pro"))
class UE_VCS_PRO_API UUEVCSProSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UUEVCSProSettings();

	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("UE-VCS-Pro"); }

	/** Preferred VCS backend provider (Git, Perforce, Plastic SCM, SVN) */
	UPROPERTY(config, EditAnywhere, Category = "General", meta = (DisplayName = "Preferred Backend"))
	EVcsBackendType PreferredBackend = EVcsBackendType::Git;

	/** Predefined description templates selectable in the submit dialog */
	UPROPERTY(config, EditAnywhere, Category = "Commit Rules & Templates", meta = (DisplayName = "Description Templates"))
	TArray<FString> DescriptionTemplates;

	/** Minimum length (in characters) required for submit descriptions */
	UPROPERTY(config, EditAnywhere, Category = "Commit Rules & Templates", meta = (ClampMin = "0", ClampMax = "500"))
	int32 MinDescriptionLength = 5;

	/** If true, requires a ticket identifier (e.g. UE-123) in commit descriptions */
	UPROPERTY(config, EditAnywhere, Category = "Commit Rules & Templates")
	bool bRequireTicketIdentifier = false;

	/** Regular expression for validating ticket identifiers (e.g. [A-Z]+-[0-9]+ for Jira) */
	UPROPERTY(config, EditAnywhere, Category = "Commit Rules & Templates")
	FString TicketRegex = TEXT("[A-Z]+-[0-9]+");

	/** Web URL pattern for linking ticket IDs (use {id} placeholder) */
	UPROPERTY(config, EditAnywhere, Category = "Issue Tracking Integration")
	FString IssueTrackerUrlTemplate = TEXT("https://github.com/issues/{id}");

	/** Automatically append session summary notes to memory.md */
	UPROPERTY(config, EditAnywhere, Category = "AI & Memory Logging")
	bool bAutoLogToMemoryFile = true;

	/** Automatically query and offer to stage referenced/dependent assets */
	UPROPERTY(config, EditAnywhere, Category = "Workflow")
	bool bAutoDetectAssetDependencies = true;

	/** Automatically verify that all modified Blueprints compile cleanly before submit */
	UPROPERTY(config, EditAnywhere, Category = "Quality Gate & Sanitizer", meta = (DisplayName = "Verify Blueprint Compilation"))
	bool bEnableBlueprintCompileCheck = true;

	/** Check for lingering redirectors or broken asset references before submit */
	UPROPERTY(config, EditAnywhere, Category = "Quality Gate & Sanitizer", meta = (DisplayName = "Check Object Redirectors"))
	bool bEnableRedirectorCheck = true;

	/** Automatically fix up object redirectors before committing */
	UPROPERTY(config, EditAnywhere, Category = "Quality Gate & Sanitizer", meta = (DisplayName = "Auto Fix Redirectors"))
	bool bAutoFixRedirectorsBeforeSubmit = false;

	/** Warn when submitting large binary files not tracked by Git LFS */
	UPROPERTY(config, EditAnywhere, Category = "Quality Gate & Sanitizer", meta = (DisplayName = "Enable Git LFS Guard"))
	bool bEnableLfsGuard = true;

	/** File size threshold in Megabytes (MB) to flag as large binary files */
	UPROPERTY(config, EditAnywhere, Category = "Quality Gate & Sanitizer", meta = (DisplayName = "LFS File Size Threshold (MB)", ClampMin = "1.0", ClampMax = "500.0"))
	float LfsFileSizeThresholdMB = 20.0f;

	/** Automatically include memory.md in submits to share project history with team */
	UPROPERTY(config, EditAnywhere, Category = "AI & Memory Logging", meta = (DisplayName = "Sync Memory Log with VCS"))
	bool bAutoCommitMemoryLog = false;
};
