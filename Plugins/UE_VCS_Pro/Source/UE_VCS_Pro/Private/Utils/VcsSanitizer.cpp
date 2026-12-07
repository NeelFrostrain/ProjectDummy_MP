// Copyright CyronicStudio. All Rights Reserved.

#include "Utils/VcsSanitizer.h"
#include "Diff/VcsAssetDiffEngine.h"
#include "Settings/UEVCSProSettings.h"
#include "Engine/Blueprint.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "AssetToolsModule.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/ObjectRedirector.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

FVcsSanitizerResult FVcsSanitizer::RunPreSubmitSanitizer(
	const TArray<FVcsFileState>& InFiles,
	const TArray<FVcsFileState>& AllPendingFiles)
{
	FVcsSanitizerResult Result;
	Result.bCanProceed = true;

	const UUEVCSProSettings* Settings = GetDefault<UUEVCSProSettings>();
	if (!Settings)
	{
		return Result;
	}

	// 1. Blueprint Compilation Verification
	if (Settings->bEnableBlueprintCompileCheck)
	{
		VerifyBlueprintCompilation(InFiles, Result.CompileErrors, Result.CompileWarnings);
		if (Result.CompileErrors.Num() > 0)
		{
			Result.bCanProceed = false;
		}
	}

	// 2. Object Redirector Check & Auto-Fix
	if (Settings->bEnableRedirectorCheck)
	{
		if (Settings->bAutoFixRedirectorsBeforeSubmit)
		{
			FixupObjectRedirectors(InFiles, Result.FixedRedirectors);
		}
	}

	// 3. Large File / Git LFS Guard
	if (Settings->bEnableLfsGuard)
	{
		CheckLargeFiles(InFiles, Settings->LfsFileSizeThresholdMB, Result.LargeUnLfsFiles);
	}

	// 4. Dependency Closure & World Partition Companion Check
	if (Settings->bAutoDetectAssetDependencies)
	{
		CheckDependencyClosures(InFiles, AllPendingFiles, Result.MissingDependencies);

		FVcsWorldPartitionReviewResult WPReview = FVcsAssetDiffEngine::ReviewWorldPartitionChanges(AllPendingFiles, &InFiles);
		for (const FString& MissingCompanion : WPReview.MissingCompanionPackages)
		{
			Result.MissingDependencies.AddUnique(MissingCompanion);
		}
	}

	// Build summary message
	TArray<FString> SummaryParts;
	if (Result.CompileErrors.Num() > 0)
	{
		SummaryParts.Add(FString::Printf(TEXT("• %d Blueprint(s) failed compilation:\n  - %s"),
			Result.CompileErrors.Num(), *FString::Join(Result.CompileErrors, TEXT("\n  - "))));
	}
	if (Result.LargeUnLfsFiles.Num() > 0)
	{
		SummaryParts.Add(FString::Printf(TEXT("• %d Large binary asset(s) exceeding %.0f MB threshold:\n  - %s"),
			Result.LargeUnLfsFiles.Num(), Settings->LfsFileSizeThresholdMB, *FString::Join(Result.LargeUnLfsFiles, TEXT("\n  - "))));
	}
	if (Result.MissingDependencies.Num() > 0)
	{
		SummaryParts.Add(FString::Printf(TEXT("• %d Unselected modified dependencies detected:\n  - %s"),
			Result.MissingDependencies.Num(), *FString::Join(Result.MissingDependencies, TEXT("\n  - "))));
	}
	if (Result.FixedRedirectors.Num() > 0)
	{
		SummaryParts.Add(FString::Printf(TEXT("• Fixed %d Object Redirector(s) automatically."), Result.FixedRedirectors.Num()));
	}

	Result.SummaryMessage = FString::Join(SummaryParts, TEXT("\n\n"));
	return Result;
}

bool FVcsSanitizer::VerifyBlueprintCompilation(
	const TArray<FVcsFileState>& InFiles,
	TArray<FString>& OutErrors,
	TArray<FString>& OutWarnings)
{
	bool bAllClean = true;

	for (const FVcsFileState& File : InFiles)
	{
		if (File.Status == EVcsFileStatus::Deleted)
		{
			continue;
		}

		FString Ext = FPaths::GetExtension(File.LocalFilePath).ToLower();
		if (Ext != TEXT("uasset"))
		{
			continue;
		}

		FString PackageName = File.AssetPath;
		if (PackageName.IsEmpty())
		{
			FPackageName::TryConvertFilenameToLongPackageName(File.LocalFilePath, PackageName);
		}

		if (PackageName.IsEmpty())
		{
			continue;
		}

		UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, *PackageName);
		if (Blueprint)
		{
			FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::None);

			if (Blueprint->Status == BS_Error)
			{
				bAllClean = false;
				OutErrors.Add(FString::Printf(TEXT("%s (Compilation Error)"), *Blueprint->GetName()));
			}
			else if (Blueprint->Status == BS_UpToDateWithWarnings)
			{
				OutWarnings.Add(FString::Printf(TEXT("%s (Compilation Warning)"), *Blueprint->GetName()));
			}
		}
	}

	return bAllClean;
}

int32 FVcsSanitizer::FixupObjectRedirectors(
	const TArray<FVcsFileState>& InFiles,
	TArray<FString>& OutFixedRedirectors)
{
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	TArray<FAssetData> RedirectorAssets;
	FARFilter Filter;
	Filter.ClassPaths.Add(UObjectRedirector::StaticClass()->GetClassPathName());
	Filter.bRecursiveClasses = true;
	Filter.bRecursivePaths = true;
	Filter.PackagePaths.Add(TEXT("/Game"));

	AssetRegistry.GetAssets(Filter, RedirectorAssets);

	TArray<UObjectRedirector*> RedirectorObjects;
	for (const FAssetData& AssetData : RedirectorAssets)
	{
		if (UObjectRedirector* Redirector = Cast<UObjectRedirector>(AssetData.GetAsset()))
		{
			RedirectorObjects.Add(Redirector);
			OutFixedRedirectors.Add(AssetData.AssetName.ToString());
		}
	}

	if (RedirectorObjects.Num() > 0)
	{
		FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");
		AssetToolsModule.Get().FixupReferencers(RedirectorObjects);
	}

	return RedirectorObjects.Num();
}

void FVcsSanitizer::CheckLargeFiles(
	const TArray<FVcsFileState>& InFiles,
	float SizeThresholdMB,
	TArray<FString>& OutLargeFiles)
{
	int64 ThresholdBytes = static_cast<int64>(SizeThresholdMB * 1024.0f * 1024.0f);

	for (const FVcsFileState& File : InFiles)
	{
		if (File.Status == EVcsFileStatus::Deleted) continue;

		if (File.FileSize > ThresholdBytes)
		{
			FString Ext = FPaths::GetExtension(File.LocalFilePath).ToLower();
			if (Ext == TEXT("uasset") || Ext == TEXT("umap") || Ext == TEXT("fbx") || Ext == TEXT("psd") || Ext == TEXT("wav") || Ext == TEXT("mp4"))
			{
				OutLargeFiles.Add(FString::Printf(TEXT("%s (%.1f MB)"), *File.GetFileName(), (float)File.FileSize / (1024.0f * 1024.0f)));
			}
		}
	}
}

void FVcsSanitizer::CheckDependencyClosures(
	const TArray<FVcsFileState>& CheckedFiles,
	const TArray<FVcsFileState>& AllPendingFiles,
	TArray<FString>& OutMissingDependencies)
{
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();

	TSet<FString> CheckedAssetPaths;
	for (const FVcsFileState& F : CheckedFiles)
	{
		if (!F.AssetPath.IsEmpty())
		{
			CheckedAssetPaths.Add(F.AssetPath);
		}
	}

	TMap<FString, FString> UncheckedModifiedAssetMap;
	for (const FVcsFileState& F : AllPendingFiles)
	{
		if (!F.AssetPath.IsEmpty() && !CheckedAssetPaths.Contains(F.AssetPath))
		{
			UncheckedModifiedAssetMap.Add(F.AssetPath, F.GetFileName());
		}
	}

	if (UncheckedModifiedAssetMap.Num() == 0)
	{
		return;
	}

	for (const FVcsFileState& Checked : CheckedFiles)
	{
		if (Checked.AssetPath.IsEmpty()) continue;

		TArray<FName> Dependencies;
		AssetRegistry.GetDependencies(FName(*Checked.AssetPath), Dependencies);

		for (const FName& Dep : Dependencies)
		{
			FString DepPath = Dep.ToString();
			if (const FString* FoundUnchecked = UncheckedModifiedAssetMap.Find(DepPath))
			{
				FString WarningMsg = FString::Printf(TEXT("%s depends on modified asset '%s' (not checked)"),
					*Checked.GetFileName(), **FoundUnchecked);
				if (!OutMissingDependencies.Contains(WarningMsg))
				{
					OutMissingDependencies.Add(WarningMsg);
				}
			}
		}
	}
}
