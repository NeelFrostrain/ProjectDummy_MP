// Copyright CyronicStudio. All Rights Reserved.

#include "Diff/VcsAssetDiffEngine.h"
#include "AssetToolsModule.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/World.h"
#include "Engine/Level.h"
#include "GameFramework/Actor.h"
#include "UObject/UObjectIterator.h"
#include "UObject/PropertyPortFlags.h"
#include "Misc/PackageName.h"

#include "Core/VcsProviderRegistry.h"
#include "Utils/VcsProcessHelper.h"
#include "PackageTools.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Misc/MessageDialog.h"

bool FVcsAssetDiffEngine::LaunchVisualDiff(const FString& InPackageOrFilePath)
{
	return LaunchVisualDiffAgainstRevision(InPackageOrFilePath, TEXT("HEAD"));
}

bool FVcsAssetDiffEngine::LaunchVisualDiffAgainstRevision(const FString& InPackageOrFilePath, const FString& InRevision)
{
	FString PackageName = InPackageOrFilePath;
	FString DiskFilePath = InPackageOrFilePath;

	if (FPackageName::IsValidLongPackageName(InPackageOrFilePath))
	{
		PackageName = InPackageOrFilePath;
		FPackageName::TryConvertLongPackageNameToFilename(PackageName, DiskFilePath, TEXT(".uasset"));
	}
	else
	{
		DiskFilePath = InPackageOrFilePath;
		FPackageName::TryConvertFilenameToLongPackageName(InPackageOrFilePath, PackageName);
	}

	FString AssetName = FPaths::GetBaseFilename(DiskFilePath);
	FString ObjectPath = PackageName + TEXT(".") + AssetName;

	UObject* CurrentAsset = nullptr;
	if (FPaths::FileExists(DiskFilePath))
	{
		CurrentAsset = StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath);
		if (!CurrentAsset)
		{
			CurrentAsset = StaticLoadObject(UObject::StaticClass(), nullptr, *PackageName);
		}
		if (!CurrentAsset)
		{
			UPackage* Pkg = UPackageTools::LoadPackage(DiskFilePath);
			if (Pkg)
			{
				CurrentAsset = FindObject<UObject>(Pkg, *AssetName);
				if (!CurrentAsset)
				{
					CurrentAsset = Pkg->FindAssetInPackage();
				}
			}
		}
	}

	FRevisionInfo OldRevisionInfo;
	OldRevisionInfo.Revision = InRevision.IsEmpty() ? TEXT("HEAD") : InRevision;
	FRevisionInfo NewRevisionInfo;
	NewRevisionInfo.Revision = TEXT("Working Copy");

	UObject* OldAsset = nullptr;
	TSharedPtr<IVcsProvider> Provider = FVcsProviderRegistry::Get().GetActiveProvider();
	if (Provider.IsValid())
	{
		FString CleanFilename = FPaths::GetCleanFilename(DiskFilePath);
		FString SafeRev = InRevision;
		SafeRev.ReplaceInline(TEXT("~"), TEXT("_"));
		SafeRev.ReplaceInline(TEXT("^"), TEXT("_"));
		SafeRev.ReplaceInline(TEXT("@"), TEXT("_"));
		SafeRev.ReplaceInline(TEXT("{"), TEXT("_"));
		SafeRev.ReplaceInline(TEXT("}"), TEXT("_"));

		const FString TempExt = FPaths::GetExtension(CleanFilename, true);
		FString TempDiffFile = FVcsProcessHelper::CreateUniqueTempFilePath(
			FString::Printf(TEXT("Diff_%s_%s"), *SafeRev, *FPaths::GetBaseFilename(CleanFilename)),
			TempExt.IsEmpty() ? TEXT(".tmp") : TempExt
		);

		FString Error;
		if (Provider->DumpRevisionToFile(DiskFilePath, InRevision, TempDiffFile, Error) && FPaths::FileExists(TempDiffFile))
		{
			UPackage* OldPkg = UPackageTools::LoadPackage(TempDiffFile);
			if (OldPkg)
			{
				OldAsset = FindObject<UObject>(OldPkg, *AssetName);
				if (!OldAsset)
				{
					OldAsset = OldPkg->FindAssetInPackage();
				}
				if (!OldAsset)
				{
					for (TObjectIterator<UObject> It; It; ++It)
					{
						if (It->GetOutermost() == OldPkg && (!CurrentAsset || It->GetClass() == CurrentAsset->GetClass()))
						{
							OldAsset = *It;
							break;
						}
					}
				}
			}
		}
	}

	if (!CurrentAsset && !OldAsset)
	{
		FMessageDialog::Open(
			EAppMsgType::Ok,
			FText::FromString(FString::Printf(TEXT("Unable to load visual diff for: %s\n\nThis file may be deleted or does not contain a visual graph."), *FPaths::GetCleanFilename(DiskFilePath)))
		);
		return false;
	}

	if (!CurrentAsset) CurrentAsset = OldAsset;
	if (!OldAsset) OldAsset = CurrentAsset;

	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");
	AssetToolsModule.Get().DiffAssets(OldAsset, CurrentAsset, OldRevisionInfo, NewRevisionInfo);
	return true;
}

bool FVcsAssetDiffEngine::LaunchVisualDiffBetweenRevisions(
	const FString& InPackageOrFilePath,
	const FString& InOldRevision,
	const FString& InNewRevision,
	FString& OutError,
	const FString& InOldFilePath)
{
	TSharedPtr<IVcsProvider> Provider = FVcsProviderRegistry::Get().GetActiveProvider();
	if (!Provider.IsValid())
	{
		OutError = TEXT("No active VCS provider.");
		return false;
	}

	FString DiskFilePath = InPackageOrFilePath;
	if (FPackageName::IsValidLongPackageName(InPackageOrFilePath))
	{
		FPackageName::TryConvertLongPackageNameToFilename(InPackageOrFilePath, DiskFilePath, TEXT(".uasset"));
	}

	const FString AssetName = FPaths::GetBaseFilename(DiskFilePath);
	const FString TempExt = FPaths::GetExtension(DiskFilePath, true);
	const FString ExtArg = TempExt.IsEmpty() ? TEXT(".uasset") : TempExt;

	auto LoadAssetFromRevision = [&](const FString& FilePathForRev, const FString& Rev, UObject*& OutAsset) -> bool
	{
		OutAsset = nullptr;
		if (Rev.IsEmpty())
		{
			return true;
		}
		const FString TempPath = FVcsProcessHelper::CreateUniqueTempFilePath(
			FString::Printf(TEXT("HistDiff_%s"), *AssetName),
			ExtArg
		);
		FString DumpErr;
		if (!Provider->DumpRevisionToFile(FilePathForRev, Rev, TempPath, DumpErr) || !FPaths::FileExists(TempPath))
		{
			IFileManager::Get().Delete(*TempPath, false, true);
			return false;
		}
		UPackage* Pkg = UPackageTools::LoadPackage(TempPath);
		if (Pkg)
		{
			OutAsset = FindObject<UObject>(Pkg, *AssetName);
			if (!OutAsset)
			{
				OutAsset = Pkg->FindAssetInPackage();
			}
		}
		return OutAsset != nullptr;
	};

	UObject* OldAsset = nullptr;
	UObject* NewAsset = nullptr;
	const FString OldPath = InOldFilePath.IsEmpty() ? DiskFilePath : InOldFilePath;
	LoadAssetFromRevision(OldPath, InOldRevision, OldAsset);
	LoadAssetFromRevision(DiskFilePath, InNewRevision, NewAsset);

	if (!OldAsset && !NewAsset)
	{
		OutError = FString::Printf(
			TEXT("Could not load Unreal asset '%s' from revision %s (the asset may have been deleted, unmaterialized in Git LFS, or is not a loadable UAsset)."),
			*FPaths::GetCleanFilename(DiskFilePath),
			*InNewRevision.Left(8)
		);
		return false;
	}

	if (!OldAsset) OldAsset = NewAsset;
	if (!NewAsset) NewAsset = OldAsset;

	FRevisionInfo OldRevInfo;
	OldRevInfo.Revision = InOldRevision.IsEmpty() ? TEXT("Initial") : InOldRevision.Left(8);
	FRevisionInfo NewRevInfo;
	NewRevInfo.Revision = InNewRevision.Left(8);

	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");
	AssetToolsModule.Get().DiffAssets(OldAsset, NewAsset, OldRevInfo, NewRevInfo);
	return true;
}

TArray<FString> FVcsAssetDiffEngine::CompareObjectProperties(UObject* OldObject, UObject* NewObject)
{
	TArray<FString> Differences;
	if (!OldObject || !NewObject || OldObject->GetClass() != NewObject->GetClass())
	{
		return Differences;
	}

	for (TFieldIterator<FProperty> PropIt(OldObject->GetClass()); PropIt; ++PropIt)
	{
		FProperty* Property = *PropIt;
		if (!Property->Identical_InContainer(OldObject, NewObject))
		{
			FString OldVal, NewVal;
			Property->ExportText_InContainer(0, OldVal, OldObject, OldObject, OldObject, PPF_None);
			Property->ExportText_InContainer(0, NewVal, NewObject, NewObject, NewObject, PPF_None);

			Differences.Add(FString::Printf(TEXT("%s: \"%s\" -> \"%s\""), *Property->GetName(), *OldVal, *NewVal));
		}
	}

	return Differences;
}

TArray<FVcsLevelActorSummary> FVcsAssetDiffEngine::InspectLevelActors(const FString& InPackageOrFilePath)
{
	TArray<FVcsLevelActorSummary> ActorsList;
	FString PackageName = InPackageOrFilePath;
	if (!FPackageName::IsValidLongPackageName(InPackageOrFilePath))
	{
		FPackageName::TryConvertFilenameToLongPackageName(InPackageOrFilePath, PackageName);
	}

	UWorld* World = Cast<UWorld>(StaticLoadObject(UWorld::StaticClass(), nullptr, *PackageName));
	if (World && World->PersistentLevel)
	{
		for (AActor* Actor : World->PersistentLevel->Actors)
		{
			if (Actor)
			{
				FVcsLevelActorSummary Summary;
				Summary.ActorName = Actor->GetActorLabel();
				Summary.ActorClass = Actor->GetClass()->GetName();
				Summary.Location = Actor->GetActorLocation();
				Summary.ComponentCount = Actor->GetComponents().Num();
				ActorsList.Add(Summary);
			}
		}
	}
	return ActorsList;
}

bool FVcsAssetDiffEngine::TryParseExternalActorPath(
	const FString& InPath,
	FString& OutMapName,
	FString& OutActorId,
	bool& bOutIsExternalObject)
{
	FString Normalized = InPath;
	FPaths::NormalizeFilename(Normalized);

	int32 MarkerIdx = Normalized.Find(TEXT("__ExternalActors__/"), ESearchCase::IgnoreCase);
	int32 MarkerLen = 19;
	bOutIsExternalObject = false;

	if (MarkerIdx == INDEX_NONE)
	{
		MarkerIdx = Normalized.Find(TEXT("__ExternalObjects__/"), ESearchCase::IgnoreCase);
		MarkerLen = 20;
		bOutIsExternalObject = true;
	}

	if (MarkerIdx == INDEX_NONE)
	{
		return false;
	}

	FString Remainder = Normalized.RightChop(MarkerIdx + MarkerLen);
	int32 SlashIdx = Remainder.Find(TEXT("/"));
	if (SlashIdx == INDEX_NONE)
	{
		OutMapName = Remainder;
		OutActorId = FPaths::GetBaseFilename(Remainder);
		return !OutMapName.IsEmpty();
	}

	// Map path may include subfolders up to the 2-char hash shard folders (e.g. MyMap/A/BC/GUID)
	TArray<FString> Parts;
	Remainder.ParseIntoArray(Parts, TEXT("/"), true);
	if (Parts.Num() >= 1)
	{
		OutMapName = Parts[0];
	}
	OutActorId = FPaths::GetBaseFilename(Normalized);
	return !OutMapName.IsEmpty();
}

bool FVcsAssetDiffEngine::ResolveExternalActorMetadata(
	const FString& InPackageOrFilePath,
	FString& OutActorLabel,
	FString& OutActorClass,
	FString& OutActorGuid)
{
	OutActorLabel.Empty();
	OutActorClass.Empty();
	OutActorGuid = FPaths::GetBaseFilename(InPackageOrFilePath);

	FString PackageName = InPackageOrFilePath;
	if (!FPackageName::IsValidLongPackageName(PackageName))
	{
		FPackageName::TryConvertFilenameToLongPackageName(InPackageOrFilePath, PackageName);
	}

	if (PackageName.IsEmpty() || !FModuleManager::Get().IsModuleLoaded("AssetRegistry"))
	{
		return false;
	}

	IAssetRegistry& AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	TArray<FAssetData> Assets;
	AssetRegistry.GetAssetsByPackageName(FName(*PackageName), Assets, true);
	if (Assets.Num() == 0)
	{
		return false;
	}

	const FAssetData& Data = Assets[0];
	OutActorClass = Data.AssetClassPath.GetAssetName().ToString();

	FString TagLabel;
	if (Data.GetTagValue(FName("ActorLabel"), TagLabel) && !TagLabel.IsEmpty())
	{
		OutActorLabel = TagLabel;
	}
	else if (Data.GetTagValue(FName("Label"), TagLabel) && !TagLabel.IsEmpty())
	{
		OutActorLabel = TagLabel;
	}
	else
	{
		OutActorLabel = Data.AssetName.ToString();
	}

	FString TagGuid;
	if (Data.GetTagValue(FName("ActorGuid"), TagGuid) && !TagGuid.IsEmpty())
	{
		OutActorGuid = TagGuid;
	}

	return true;
}

FVcsWorldPartitionReviewResult FVcsAssetDiffEngine::ReviewWorldPartitionChanges(
	const TArray<FVcsFileState>& PendingFiles,
	const TArray<FVcsFileState>* SelectedSubset,
	const FString& BaseRevision)
{
	FVcsWorldPartitionReviewResult Result;
	Result.bSuccess = true;

	TSet<FString> SelectedPaths;
	if (SelectedSubset)
	{
		for (const FVcsFileState& Sel : *SelectedSubset)
		{
			SelectedPaths.Add(Sel.RelativeFilePath);
		}
	}

	TSet<FString> SelectedMaps;
	TMap<FString, TArray<FString>> UnselectedActorsByMap;

	for (const FVcsFileState& File : PendingFiles)
	{
		const FString CheckPath = !File.AssetPath.IsEmpty() ? File.AssetPath : File.RelativeFilePath;
		const bool bIsSelected = !SelectedSubset || SelectedPaths.Contains(File.RelativeFilePath);

		if (File.RelativeFilePath.EndsWith(TEXT(".umap"), ESearchCase::IgnoreCase))
		{
			FString MapBase = FPaths::GetBaseFilename(File.RelativeFilePath);
			if (bIsSelected)
			{
				SelectedMaps.Add(MapBase);
			}
		}

		FString MapName, ActorId;
		bool bIsExtObj = false;
		if (TryParseExternalActorPath(CheckPath, MapName, ActorId, bIsExtObj))
		{
			if (Result.MapName.IsEmpty())
			{
				Result.MapName = MapName;
			}

			FVcsWorldPartitionActorDiff Diff;
			Diff.MapName = MapName;
			Diff.PackagePath = CheckPath;
			Diff.ActorGuid = ActorId;
			Diff.ChangeType = File.Status;

			FString ResolvedLabel, ResolvedClass, ResolvedGuid;
			if (ResolveExternalActorMetadata(CheckPath, ResolvedLabel, ResolvedClass, ResolvedGuid))
			{
				Diff.ActorLabel = ResolvedLabel;
				Diff.ActorClass = ResolvedClass;
				Diff.ActorGuid = ResolvedGuid;
			}
			else
			{
				Diff.ActorLabel = FString::Printf(TEXT("%s (%s)"), *ActorId.Left(12), bIsExtObj ? TEXT("ExternalObject") : TEXT("ExternalActor"));
				Diff.ActorClass = bIsExtObj ? TEXT("ExternalObject") : TEXT("Actor");
			}

			Diff.Details = FString::Printf(TEXT("[%s] %s (%s) in map '%s'"),
				*File.GetStatusText().ToString(),
				*Diff.ActorLabel,
				*Diff.ActorClass,
				*MapName);

			Result.ActorDiffs.Add(MoveTemp(Diff));

			if (SelectedSubset && !bIsSelected)
			{
				UnselectedActorsByMap.FindOrAdd(MapName).Add(
					FString::Printf(TEXT("%s (%s)"), *Result.ActorDiffs.Last().ActorLabel, *File.RelativeFilePath)
				);
			}
		}
	}

	// Detect missing companion OFPA packages when a map is selected for submit
	for (const FString& MapName : SelectedMaps)
	{
		if (const TArray<FString>* MissingActors = UnselectedActorsByMap.Find(MapName))
		{
			for (const FString& Missing : *MissingActors)
			{
				Result.MissingCompanionPackages.Add(
					FString::Printf(TEXT("Map '%s' has unselected external actor/object: %s"), *MapName, *Missing)
				);
			}
		}
	}

	// Also check AssetRegistry dependencies of selected OFPA packages against unselected pending files
	if (SelectedSubset && FModuleManager::Get().IsModuleLoaded("AssetRegistry"))
	{
		IAssetRegistry& AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TMap<FString, const FVcsFileState*> PendingByPackage;
		for (const FVcsFileState& File : PendingFiles)
		{
			if (!File.AssetPath.IsEmpty())
			{
				PendingByPackage.Add(File.AssetPath, &File);
			}
		}

		for (const FVcsFileState& Sel : *SelectedSubset)
		{
			FString MapName, ActorId;
			bool bIsExtObj = false;
			if (!Sel.AssetPath.IsEmpty() && TryParseExternalActorPath(Sel.AssetPath, MapName, ActorId, bIsExtObj))
			{
				TArray<FName> Deps;
				AssetRegistry.GetDependencies(FName(*Sel.AssetPath), Deps);
				for (const FName& Dep : Deps)
				{
					FString DepStr = Dep.ToString();
					if (const FVcsFileState** PendingDep = PendingByPackage.Find(DepStr))
					{
						if (!SelectedPaths.Contains((*PendingDep)->RelativeFilePath))
						{
							Result.MissingCompanionPackages.AddUnique(
								FString::Printf(TEXT("External actor in '%s' depends on unselected package: %s"), *MapName, *(*PendingDep)->RelativeFilePath)
							);
						}
					}
				}
			}
		}
	}

	int32 AddedCount = 0, ModifiedCount = 0, DeletedCount = 0;
	for (const FVcsWorldPartitionActorDiff& D : Result.ActorDiffs)
	{
		if (D.ChangeType == EVcsFileStatus::Added || D.ChangeType == EVcsFileStatus::Untracked) ++AddedCount;
		else if (D.ChangeType == EVcsFileStatus::Deleted) ++DeletedCount;
		else ++ModifiedCount;
	}

	Result.Summary = FString::Printf(
		TEXT("World Partition / OFPA: %d actor(s) (%d added, %d modified, %d deleted), %d missing companion warning(s)."),
		Result.ActorDiffs.Num(), AddedCount, ModifiedCount, DeletedCount, Result.MissingCompanionPackages.Num()
	);

	return Result;
}

