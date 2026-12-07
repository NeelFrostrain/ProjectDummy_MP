// Copyright CyronicStudio. All Rights Reserved.

#include "Utils/VcsBlueprintRecompiler.h"
#include "Engine/Blueprint.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/UObjectIterator.h"

int32 FVcsBlueprintRecompiler::RecompileBlueprints(const TArray<FString>& ModifiedFiles, FString& OutSummary)
{
	int32 SuccessCount = 0;
	int32 FailCount = 0;
	TArray<FString> CompiledNames;

	for (const FString& File : ModifiedFiles)
	{
		FString Ext = FPaths::GetExtension(File).ToLower();
		if (Ext != TEXT("uasset"))
		{
			continue;
		}

		FString PackageName;
		if (!FPackageName::TryConvertFilenameToLongPackageName(File, PackageName))
		{
			if (File.StartsWith(TEXT("/Game/")))
			{
				PackageName = File;
			}
			else
			{
				continue;
			}
		}

		UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, *PackageName);
		if (Blueprint)
		{
			FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::None);
			if (Blueprint->Status == BS_UpToDate || Blueprint->Status == BS_UpToDateWithWarnings)
			{
				SuccessCount++;
				CompiledNames.Add(Blueprint->GetName());
			}
			else
			{
				FailCount++;
			}
		}
	}

	if (SuccessCount > 0 || FailCount > 0)
	{
		OutSummary = FString::Printf(
			TEXT("Recompiled %d Blueprint(s) successfully (%s)%s"),
			SuccessCount,
			*FString::Join(CompiledNames, TEXT(", ")),
			FailCount > 0 ? *FString::Printf(TEXT(", %d failed"), FailCount) : TEXT("")
		);
	}
	else
	{
		OutSummary = TEXT("No Blueprints required recompilation.");
	}

	return SuccessCount;
}

int32 FVcsBlueprintRecompiler::RecompileAllDirtyBlueprints(FString& OutSummary)
{
	int32 CompiledCount = 0;
	int32 FailCount = 0;

	for (TObjectIterator<UBlueprint> It; It; ++It)
	{
		UBlueprint* BP = *It;
		if (BP && BP->Status != BS_UpToDate && BP->Status != BS_UpToDateWithWarnings)
		{
			FKismetEditorUtilities::CompileBlueprint(BP, EBlueprintCompileOptions::None);
			if (BP->Status == BS_UpToDate || BP->Status == BS_UpToDateWithWarnings)
			{
				CompiledCount++;
			}
			else
			{
				FailCount++;
			}
		}
	}

	OutSummary = FString::Printf(TEXT("Recompiled %d dirty Blueprint(s)%s"), CompiledCount, FailCount > 0 ? *FString::Printf(TEXT(", %d failed"), FailCount) : TEXT(""));
	return CompiledCount;
}
