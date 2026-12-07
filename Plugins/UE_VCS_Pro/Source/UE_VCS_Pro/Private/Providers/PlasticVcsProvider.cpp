// Copyright CyronicStudio. All Rights Reserved.

#include "Providers/PlasticVcsProvider.h"
#include "Utils/VcsProcessHelper.h"
#include "Core/VcsMemoryLogger.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

FPlasticVcsProvider::FPlasticVcsProvider()
{
	CmExecutablePath = TEXT("cm");
}

FName FPlasticVcsProvider::GetProviderName() const
{
	return FName("Plastic");
}

EVcsBackendType FPlasticVcsProvider::GetBackendType() const
{
	return EVcsBackendType::Plastic;
}

bool FPlasticVcsProvider::RunCmCommand(const FString& Arguments, FString& OutStdOut, FString& OutStdErr, int32& OutReturnCode, int32 TimeoutSeconds) const
{
	return FVcsProcessHelper::RunProcess(CmExecutablePath, Arguments, FPaths::ProjectDir(), OutStdOut, OutStdErr, OutReturnCode, TimeoutSeconds);
}

bool FPlasticVcsProvider::IsAvailable() const
{
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bRan = FVcsProcessHelper::RunProcess(CmExecutablePath, TEXT("version"), FPaths::ProjectDir(), StdOut, StdErr, ReturnCode, 5);
	return bRan && ReturnCode == 0;
}

bool FPlasticVcsProvider::Initialize()
{
	CmExecutablePath = FVcsProcessHelper::FindExecutable(TEXT("cm"));
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	if (RunCmCommand(TEXT("status --short"), StdOut, StdErr, ReturnCode, 5) && ReturnCode == 0)
	{
		bIsInitialized = true;
		return true;
	}
	bIsInitialized = false;
	return false;
}

FVcsStatus FPlasticVcsProvider::GetStatus()
{
	FVcsStatus Status;
	Status.BackendType = EVcsBackendType::Plastic;
	Status.BackendName = TEXT("Plastic SCM");
	Status.CurrentBranch = CurrentBranch.IsEmpty() ? TEXT("/main") : CurrentBranch;
	Status.bIsAvailable = IsAvailable();
	return Status;
}

TArray<FVcsFileState> FPlasticVcsProvider::GetPendingChanges()
{
	TArray<FVcsFileState> Result;
	if (!bIsInitialized && !Initialize()) return Result;

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	// cm status --machinereadable --all
	if (!RunCmCommand(TEXT("status --machinereadable --all"), StdOut, StdErr, ReturnCode, 15) || ReturnCode != 0)
	{
		return Result;
	}

	TArray<FString> Lines;
	StdOut.ParseIntoArrayLines(Lines, true);

	for (const FString& Line : Lines)
	{
		TArray<FString> Parts;
		Line.ParseIntoArray(Parts, TEXT(" "));
		if (Parts.Num() >= 2)
		{
			FString StatusCode = Parts[0];
			FString FilePath = Line.RightChop(StatusCode.Len() + 1).TrimStartAndEnd();

			FVcsFileState State;
			State.LocalFilePath = FPaths::Combine(FPaths::ProjectDir(), FilePath);
			State.RelativeFilePath = FilePath;
			State.bIsSelected = true;

			if (StatusCode == TEXT("CO")) State.Status = EVcsFileStatus::Modified;
			else if (StatusCode == TEXT("AD")) State.Status = EVcsFileStatus::Added;
			else if (StatusCode == TEXT("PR")) State.Status = EVcsFileStatus::Untracked;
			else if (StatusCode == TEXT("DE")) State.Status = EVcsFileStatus::Deleted;
			else State.Status = EVcsFileStatus::Modified;

			if (FPaths::FileExists(State.LocalFilePath))
			{
				State.FileSize = IFileManager::Get().FileSize(*State.LocalFilePath);
				State.ModificationTime = IFileManager::Get().GetTimeStamp(*State.LocalFilePath);
			}

			Result.Add(State);
		}
	}

	return Result;
}

FVcsDiffResult FPlasticVcsProvider::GetDiff(const FString& InFilePath)
{
	FVcsDiffResult Result;
	Result.FilePath = InFilePath;
	FString Ext = FPaths::GetExtension(InFilePath).ToLower();
	if (Ext == TEXT("uasset") || Ext == TEXT("umap"))
	{
		Result.bIsBinary = true;
		Result.bSuccess = true;
		Result.ErrorMessage = TEXT("Binary asset: Visual property comparison available.");
		return Result;
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	if (RunCmCommand(FString::Printf(TEXT("diff \"%s\""), *InFilePath), StdOut, StdErr, ReturnCode, 15))
	{
		Result.RawDiffText = StdOut;
		Result.bSuccess = true;
	}
	return Result;
}

bool FPlasticVcsProvider::Submit(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError, FString& OutCommitId)
{
	if (InFiles.Num() == 0) return false;

	FString QuotedFiles;
	for (const FString& F : InFiles) QuotedFiles += FString::Printf(TEXT("\"%s\" "), *F);

	FString CleanDesc = InDescription.Replace(TEXT("\""), TEXT("\\\""));
	FString Command = FString::Printf(TEXT("ci -c=\"%s\" %s"), *CleanDesc, *QuotedFiles);

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bSuccess = RunCmCommand(Command, StdOut, StdErr, ReturnCode, 30);
	if (!bSuccess || ReturnCode != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Plastic SCM");
	LogEntry.BranchOrChangelist = CurrentBranch;
	LogEntry.Action = TEXT("Submit");
	for (const FString& File : InFiles)
	{
		LogEntry.Files.Add(FPaths::GetCleanFilename(File));
	}
	LogEntry.Description = InDescription;
	LogEntry.Result = TEXT("Success");

	FVcsMemoryLogger::Get().LogSession(LogEntry);
	return true;
}

bool FPlasticVcsProvider::Revert(const TArray<FString>& InFiles, FString& OutError)
{
	if (InFiles.Num() == 0) return false;

	FString QuotedFiles;
	for (const FString& F : InFiles) QuotedFiles += FString::Printf(TEXT("\"%s\" "), *F);

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bSuccess = RunCmCommand(TEXT("unco ") + QuotedFiles, StdOut, StdErr, ReturnCode, 15);
	if (!bSuccess || ReturnCode != 0)
	{
		OutError = StdErr;
		return false;
	}

	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Plastic SCM");
	LogEntry.Action = TEXT("Revert");
	for (const FString& File : InFiles) LogEntry.Files.Add(FPaths::GetCleanFilename(File));
	LogEntry.Description = TEXT("Unchecked out Plastic files");
	LogEntry.Result = TEXT("Success");
	FVcsMemoryLogger::Get().LogSession(LogEntry);

	return true;
}

TArray<FVcsHistoryEntry> FPlasticVcsProvider::GetHistory(const FString& InFilePath, int32 MaxCount)
{
	TArray<FVcsHistoryEntry> Result;
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	FString Command = InFilePath.IsEmpty() ? FString::Printf(TEXT("log --maxchangesets=%d"), MaxCount) : FString::Printf(TEXT("log --maxchangesets=%d \"%s\""), MaxCount, *InFilePath);

	if (RunCmCommand(Command, StdOut, StdErr, ReturnCode, 15) && ReturnCode == 0)
	{
		TArray<FString> Lines;
		StdOut.ParseIntoArrayLines(Lines, false);
		for (const FString& Line : Lines)
		{
			FVcsHistoryEntry Entry;
			Entry.Message = Line;
			Result.Add(Entry);
		}
	}
	return Result;
}

bool FPlasticVcsProvider::Sync(FString& OutMessage)
{
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bSuccess = RunCmCommand(TEXT("update"), StdOut, StdErr, ReturnCode, 60);
	OutMessage = StdOut;

	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Plastic SCM");
	LogEntry.Action = TEXT("Sync");
	LogEntry.Description = TEXT("cm update");
	LogEntry.Result = bSuccess ? TEXT("Success") : TEXT("Failed");
	FVcsMemoryLogger::Get().LogSession(LogEntry);

	return bSuccess && ReturnCode == 0;
}

bool FPlasticVcsProvider::Shelve(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError)
{
	FString StdOut, StdErr;
	int32 Ret = 0;
	FString SafeDescription = InDescription.IsEmpty() ? TEXT("UE-VCS-Pro Shelve") : InDescription;

	FString Command = FString::Printf(TEXT("shelve create \"%s\""), *SafeDescription);
	if (InFiles.Num() > 0)
	{
		for (const FString& F : InFiles)
		{
			Command += FString::Printf(TEXT(" \"%s\""), *F);
		}
	}

	bool bSuccess = RunCmCommand(Command, StdOut, StdErr, Ret, 30);
	if (!bSuccess || Ret != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	// Auto-log to memory.md
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Plastic SCM");
	LogEntry.Action = TEXT("Shelve");
	for (const FString& File : InFiles)
	{
		LogEntry.Files.Add(FPaths::GetCleanFilename(File));
	}
	LogEntry.Description = SafeDescription;
	LogEntry.Result = TEXT("Success (Shelved in Plastic)");
	LogEntry.Conflicts = TEXT("none");

	FVcsMemoryLogger::Get().LogSession(LogEntry);
	return true;
}

bool FPlasticVcsProvider::Unshelve(const FString& InShelveIdOrName, FString& OutError)
{
	if (InShelveIdOrName.IsEmpty())
	{
		OutError = TEXT("Plastic unshelve requires a valid shelve ID (e.g. sh:1).");
		return false;
	}

	FString StdOut, StdErr;
	int32 Ret = 0;
	FString Command = FString::Printf(TEXT("shelve apply %s"), *InShelveIdOrName);

	bool bSuccess = RunCmCommand(Command, StdOut, StdErr, Ret, 30);
	if (!bSuccess || Ret != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	// Auto-log to memory.md
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Plastic SCM");
	LogEntry.Action = TEXT("Unshelve");
	LogEntry.Description = FString::Printf(TEXT("Applied shelve %s"), *InShelveIdOrName);
	LogEntry.Result = TEXT("Success");
	LogEntry.Conflicts = TEXT("none");

	FVcsMemoryLogger::Get().LogSession(LogEntry);
	return true;
}


FVcsProviderCapabilities FPlasticVcsProvider::GetCapabilities() const
{
	FVcsProviderCapabilities Caps;
	Caps.bSupportsBranches = bIsInitialized;
	Caps.bSupportsShelving = bIsInitialized;
	Caps.bSupportsWorldPartitionReview = true;
	return Caps;
}
