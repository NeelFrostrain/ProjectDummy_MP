// Copyright CyronicStudio. All Rights Reserved.

#include "Providers/SvnVcsProvider.h"
#include "Utils/VcsProcessHelper.h"
#include "Core/VcsMemoryLogger.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

FSvnVcsProvider::FSvnVcsProvider()
{
	SvnExecutablePath = TEXT("svn");
}

FName FSvnVcsProvider::GetProviderName() const
{
	return FName("SVN");
}

EVcsBackendType FSvnVcsProvider::GetBackendType() const
{
	return EVcsBackendType::SVN;
}

bool FSvnVcsProvider::RunSvnCommand(const FString& Arguments, FString& OutStdOut, FString& OutStdErr, int32& OutReturnCode, int32 TimeoutSeconds) const
{
	return FVcsProcessHelper::RunProcess(SvnExecutablePath, Arguments, FPaths::ProjectDir(), OutStdOut, OutStdErr, OutReturnCode, TimeoutSeconds);
}

bool FSvnVcsProvider::IsAvailable() const
{
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bRan = FVcsProcessHelper::RunProcess(SvnExecutablePath, TEXT("--version --quiet"), FPaths::ProjectDir(), StdOut, StdErr, ReturnCode, 5);
	return bRan && ReturnCode == 0;
}

bool FSvnVcsProvider::Initialize()
{
	SvnExecutablePath = FVcsProcessHelper::FindExecutable(TEXT("svn"));
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	if (RunSvnCommand(TEXT("info"), StdOut, StdErr, ReturnCode, 5) && ReturnCode == 0)
	{
		TArray<FString> Lines;
		StdOut.ParseIntoArrayLines(Lines, true);
		for (const FString& Line : Lines)
		{
			if (Line.StartsWith(TEXT("URL:"))) RepositoryUrl = Line.RightChop(4).TrimStartAndEnd();
			else if (Line.StartsWith(TEXT("Revision:"))) CurrentRevision = Line.RightChop(9).TrimStartAndEnd();
		}
		bIsInitialized = true;
		return true;
	}
	bIsInitialized = false;
	return false;
}

FVcsStatus FSvnVcsProvider::GetStatus()
{
	FVcsStatus Status;
	Status.BackendType = EVcsBackendType::SVN;
	Status.BackendName = TEXT("SVN");
	Status.ServerUrl = RepositoryUrl;
	Status.CurrentBranch = CurrentRevision.IsEmpty() ? TEXT("r0") : FString::Printf(TEXT("r%s"), *CurrentRevision);
	Status.bIsAvailable = IsAvailable();
	return Status;
}

TArray<FVcsFileState> FSvnVcsProvider::GetPendingChanges()
{
	TArray<FVcsFileState> Result;
	if (!bIsInitialized && !Initialize()) return Result;

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	if (!RunSvnCommand(TEXT("status"), StdOut, StdErr, ReturnCode, 15) || ReturnCode != 0)
	{
		return Result;
	}

	TArray<FString> Lines;
	StdOut.ParseIntoArrayLines(Lines, true);

	for (const FString& Line : Lines)
	{
		if (Line.Len() < 8) continue;

		TCHAR Code = Line[0];
		FString FilePath = Line.RightChop(8).TrimStartAndEnd();

		FVcsFileState State;
		State.LocalFilePath = FPaths::Combine(FPaths::ProjectDir(), FilePath);
		State.RelativeFilePath = FilePath;
		State.bIsSelected = true;

		if (Code == 'M') State.Status = EVcsFileStatus::Modified;
		else if (Code == 'A') State.Status = EVcsFileStatus::Added;
		else if (Code == 'D') State.Status = EVcsFileStatus::Deleted;
		else if (Code == '?') State.Status = EVcsFileStatus::Untracked;
		else if (Code == 'C') State.Status = EVcsFileStatus::Conflicted;
		else State.Status = EVcsFileStatus::Modified;

		if (FPaths::FileExists(State.LocalFilePath))
		{
			State.FileSize = IFileManager::Get().FileSize(*State.LocalFilePath);
			State.ModificationTime = IFileManager::Get().GetTimeStamp(*State.LocalFilePath);
		}

		Result.Add(State);
	}

	return Result;
}

FVcsDiffResult FSvnVcsProvider::GetDiff(const FString& InFilePath)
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
	if (RunSvnCommand(FString::Printf(TEXT("diff \"%s\""), *InFilePath), StdOut, StdErr, ReturnCode, 15))
	{
		Result.RawDiffText = StdOut;
		Result.bSuccess = true;
	}
	return Result;
}

bool FSvnVcsProvider::Submit(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError, FString& OutCommitId)
{
	if (InFiles.Num() == 0) return false;

	FString QuotedFiles;
	for (const FString& F : InFiles) QuotedFiles += FString::Printf(TEXT("\"%s\" "), *F);

	FString CleanDesc = InDescription.Replace(TEXT("\""), TEXT("\\\""));
	FString Command = FString::Printf(TEXT("commit -m \"%s\" %s"), *CleanDesc, *QuotedFiles);

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bSuccess = RunSvnCommand(Command, StdOut, StdErr, ReturnCode, 30);
	if (!bSuccess || ReturnCode != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	// Extract revision number (e.g. Committed revision 42.)
	int32 RevIdx = StdOut.Find(TEXT("Committed revision "));
	if (RevIdx != INDEX_NONE)
	{
		OutCommitId = StdOut.Mid(RevIdx + 19).TrimStartAndEnd();
		OutCommitId.ReplaceInline(TEXT("."), TEXT(""));
	}

	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("SVN");
	LogEntry.BranchOrChangelist = OutCommitId;
	LogEntry.Action = TEXT("Submit");
	for (const FString& File : InFiles) LogEntry.Files.Add(FPaths::GetCleanFilename(File));
	LogEntry.Description = InDescription;
	LogEntry.Result = FString::Printf(TEXT("Success (r%s)"), *OutCommitId);

	FVcsMemoryLogger::Get().LogSession(LogEntry);
	return true;
}

bool FSvnVcsProvider::Revert(const TArray<FString>& InFiles, FString& OutError)
{
	if (InFiles.Num() == 0) return false;

	FString QuotedFiles;
	for (const FString& F : InFiles) QuotedFiles += FString::Printf(TEXT("\"%s\" "), *F);

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bSuccess = RunSvnCommand(TEXT("revert ") + QuotedFiles, StdOut, StdErr, ReturnCode, 15);
	if (!bSuccess || ReturnCode != 0)
	{
		OutError = StdErr;
		return false;
	}

	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("SVN");
	LogEntry.Action = TEXT("Revert");
	for (const FString& File : InFiles) LogEntry.Files.Add(FPaths::GetCleanFilename(File));
	LogEntry.Description = TEXT("Reverted SVN changes");
	LogEntry.Result = TEXT("Success");
	FVcsMemoryLogger::Get().LogSession(LogEntry);

	return true;
}

TArray<FVcsHistoryEntry> FSvnVcsProvider::GetHistory(const FString& InFilePath, int32 MaxCount)
{
	TArray<FVcsHistoryEntry> Result;
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	FString Command = InFilePath.IsEmpty() ? FString::Printf(TEXT("log -l %d"), MaxCount) : FString::Printf(TEXT("log -l %d \"%s\""), MaxCount, *InFilePath);

	if (RunSvnCommand(Command, StdOut, StdErr, ReturnCode, 15) && ReturnCode == 0)
	{
		TArray<FString> Lines;
		StdOut.ParseIntoArrayLines(Lines, false);
		for (const FString& Line : Lines)
		{
			if (Line.StartsWith(TEXT("r")) && Line.Contains(TEXT(" | ")))
			{
				TArray<FString> Parts;
				Line.ParseIntoArray(Parts, TEXT(" | "));
				if (Parts.Num() >= 3)
				{
					FVcsHistoryEntry Entry;
					Entry.RevisionId = Parts[0];
					Entry.ShortRevisionId = Parts[0];
					Entry.Author = Parts[1];
					Entry.Message = Line;
					Result.Add(Entry);
				}
			}
		}
	}
	return Result;
}

bool FSvnVcsProvider::Sync(FString& OutMessage)
{
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bSuccess = RunSvnCommand(TEXT("update"), StdOut, StdErr, ReturnCode, 60);
	OutMessage = StdOut;

	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("SVN");
	LogEntry.Action = TEXT("Sync");
	LogEntry.Description = TEXT("svn update");
	LogEntry.Result = bSuccess ? TEXT("Success") : TEXT("Failed");
	FVcsMemoryLogger::Get().LogSession(LogEntry);

	return bSuccess && ReturnCode == 0;
}

bool FSvnVcsProvider::Shelve(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError)
{
	FString StdOut, StdErr;
	int32 Ret = 0;
	FString SafeName = InDescription.IsEmpty() ? TEXT("shelve_patch") : InDescription.Replace(TEXT(" "), TEXT("_"));

	// Try svn shelve-save (SVN 1.10+)
	FString Command = FString::Printf(TEXT("shelve-save %s"), *SafeName);
	if (InFiles.Num() > 0)
	{
		for (const FString& F : InFiles)
		{
			Command += FString::Printf(TEXT(" \"%s\""), *F);
		}
	}

	bool bSuccess = RunSvnCommand(Command, StdOut, StdErr, Ret, 30);
	if (!bSuccess || Ret != 0)
	{
		// Fallback to svn shelve or diff
		Command = FString::Printf(TEXT("shelve %s"), *SafeName);
		bSuccess = RunSvnCommand(Command, StdOut, StdErr, Ret, 30);
		if (!bSuccess || Ret != 0)
		{
			OutError = StdErr.IsEmpty() ? StdOut : StdErr;
			return false;
		}
	}

	// Auto-log to memory.md
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("SVN");
	LogEntry.Action = TEXT("Shelve");
	for (const FString& File : InFiles)
	{
		LogEntry.Files.Add(FPaths::GetCleanFilename(File));
	}
	LogEntry.Description = InDescription;
	LogEntry.Result = TEXT("Success (Shelved in SVN)");
	LogEntry.Conflicts = TEXT("none");

	FVcsMemoryLogger::Get().LogSession(LogEntry);
	return true;
}

bool FSvnVcsProvider::Unshelve(const FString& InShelveIdOrName, FString& OutError)
{
	if (InShelveIdOrName.IsEmpty())
	{
		OutError = TEXT("SVN unshelve requires a valid shelve name.");
		return false;
	}

	FString StdOut, StdErr;
	int32 Ret = 0;
	FString Command = FString::Printf(TEXT("unshelve %s"), *InShelveIdOrName);

	bool bSuccess = RunSvnCommand(Command, StdOut, StdErr, Ret, 30);
	if (!bSuccess || Ret != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	// Auto-log to memory.md
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("SVN");
	LogEntry.Action = TEXT("Unshelve");
	LogEntry.Description = FString::Printf(TEXT("Unshelved %s"), *InShelveIdOrName);
	LogEntry.Result = TEXT("Success");
	LogEntry.Conflicts = TEXT("none");

	FVcsMemoryLogger::Get().LogSession(LogEntry);
	return true;
}


FVcsProviderCapabilities FSvnVcsProvider::GetCapabilities() const
{
	FVcsProviderCapabilities Caps;
	Caps.bSupportsWorldPartitionReview = true;
	return Caps;
}
