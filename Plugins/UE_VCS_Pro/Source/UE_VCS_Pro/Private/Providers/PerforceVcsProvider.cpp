// Copyright CyronicStudio. All Rights Reserved.

#include "Providers/PerforceVcsProvider.h"
#include "Utils/VcsProcessHelper.h"
#include "Core/VcsMemoryLogger.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"

FPerforceVcsProvider::FPerforceVcsProvider()
{
	P4ExecutablePath = TEXT("p4");
}

FName FPerforceVcsProvider::GetProviderName() const
{
	return FName("Perforce");
}

EVcsBackendType FPerforceVcsProvider::GetBackendType() const
{
	return EVcsBackendType::Perforce;
}

bool FPerforceVcsProvider::RunP4Command(const FString& Arguments, FString& OutStdOut, FString& OutStdErr, int32& OutReturnCode, int32 TimeoutSeconds) const
{
	FString WorkingDir = FPaths::ProjectDir();
	return FVcsProcessHelper::RunProcess(P4ExecutablePath, Arguments, WorkingDir, OutStdOut, OutStdErr, OutReturnCode, TimeoutSeconds);
}

bool FPerforceVcsProvider::IsAvailable() const
{
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bRan = FVcsProcessHelper::RunProcess(P4ExecutablePath, TEXT("info"), FPaths::ProjectDir(), StdOut, StdErr, ReturnCode, 5);
	return bRan && ReturnCode == 0;
}

bool FPerforceVcsProvider::Initialize()
{
	P4ExecutablePath = FVcsProcessHelper::FindExecutable(TEXT("p4"));

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	if (RunP4Command(TEXT("info"), StdOut, StdErr, ReturnCode, 5) && ReturnCode == 0)
	{
		TArray<FString> Lines;
		StdOut.ParseIntoArrayLines(Lines, true);
		for (const FString& Line : Lines)
		{
			if (Line.StartsWith(TEXT("Server address:"))) P4Port = Line.RightChop(15).TrimStartAndEnd();
			else if (Line.StartsWith(TEXT("Client name:"))) P4Client = Line.RightChop(12).TrimStartAndEnd();
			else if (Line.StartsWith(TEXT("User name:"))) P4User = Line.RightChop(10).TrimStartAndEnd();
		}
		bIsInitialized = true;
		return true;
	}

	bIsInitialized = false;
	return false;
}

FVcsStatus FPerforceVcsProvider::GetStatus()
{
	FVcsStatus Status;
	Status.BackendType = EVcsBackendType::Perforce;
	Status.BackendName = TEXT("Perforce");
	Status.ServerUrl = P4Port;
	Status.CurrentBranch = P4Client.IsEmpty() ? TEXT("default") : P4Client;
	Status.UserName = P4User;
	Status.bIsAvailable = IsAvailable();
	return Status;
}

EVcsFileStatus FPerforceVcsProvider::ParseP4Action(const FString& Action) const
{
	if (Action == TEXT("add")) return EVcsFileStatus::Added;
	if (Action == TEXT("edit")) return EVcsFileStatus::Modified;
	if (Action == TEXT("delete")) return EVcsFileStatus::Deleted;
	if (Action == TEXT("move/add") || Action == TEXT("move/delete")) return EVcsFileStatus::Renamed;
	if (Action == TEXT("integrate") || Action == TEXT("branch")) return EVcsFileStatus::Added;
	return EVcsFileStatus::Modified;
}

void FPerforceVcsProvider::BatchResolveDepotPaths(const TArray<FString>& DepotPaths, TMap<FString, FString>& OutDepotToClient)
{
	if (CachedMappingClient != P4Client)
	{
		DepotToClientPathCache.Reset();
		CachedMappingClient = P4Client;
	}

	TArray<FString> UncachedPaths;
	for (const FString& DepotPath : DepotPaths)
	{
		if (const FString* Cached = DepotToClientPathCache.Find(DepotPath))
		{
			OutDepotToClient.Add(DepotPath, *Cached);
		}
		else
		{
			UncachedPaths.AddUnique(DepotPath);
		}
	}

	const int32 BatchSize = 50;
	for (int32 i = 0; i < UncachedPaths.Num(); i += BatchSize)
	{
		TArray<FString> QuotedChunk;
		for (int32 j = i; j < FMath::Min(i + BatchSize, UncachedPaths.Num()); ++j)
		{
			QuotedChunk.Add(FString::Printf(TEXT("\"%s\""), *UncachedPaths[j]));
		}

		FString WhereOut, WhereErr;
		int32 WhereCode = 0;
		const FString Cmd = TEXT("-ztag where ") + FString::Join(QuotedChunk, TEXT(" "));
		if (RunP4Command(Cmd, WhereOut, WhereErr, WhereCode, 15) && WhereCode == 0)
		{
			TArray<FString> Lines;
			WhereOut.ParseIntoArrayLines(Lines, false);
			FString CurrentDepot;
			FString CurrentPath;
			bool bUnmap = false;

			auto FlushRecord = [&]()
			{
				if (!bUnmap && !CurrentDepot.IsEmpty() && !CurrentPath.IsEmpty())
				{
					FPaths::NormalizeFilename(CurrentPath);
					DepotToClientPathCache.Add(CurrentDepot, CurrentPath);
					OutDepotToClient.Add(CurrentDepot, CurrentPath);
				}
				CurrentDepot.Empty();
				CurrentPath.Empty();
				bUnmap = false;
			};

			for (const FString& RawLine : Lines)
			{
				FString Line = RawLine.TrimEnd();
				if (Line.IsEmpty())
				{
					FlushRecord();
					continue;
				}
				if (Line.StartsWith(TEXT("... unmap")))
				{
					bUnmap = true;
				}
				else if (Line.StartsWith(TEXT("... depotFile ")))
				{
					CurrentDepot = Line.RightChop(14).TrimStartAndEnd();
				}
				else if (Line.StartsWith(TEXT("... path ")))
				{
					CurrentPath = Line.RightChop(9).TrimStartAndEnd();
				}
			}
			FlushRecord();
		}
	}
}

TArray<FVcsFileState> FPerforceVcsProvider::GetPendingChanges()
{
	TArray<FVcsFileState> Result;
	if (!bIsInitialized && !Initialize()) return Result;

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	// p4 opened returns: //depot/path/file#rev - action default change (type) by user@client *locked*
	if (!RunP4Command(TEXT("opened"), StdOut, StdErr, ReturnCode, 15) || ReturnCode != 0)
	{
		return Result;
	}

	TArray<FString> Lines;
	StdOut.ParseIntoArrayLines(Lines, true);

	struct FParsedOpenedLine
	{
		FString DepotPath;
		FString Action;
		bool bIsLocked = false;
	};
	TArray<FParsedOpenedLine> ParsedLines;
	TArray<FString> DepotPathsToResolve;

	for (const FString& Line : Lines)
	{
		// Parse "//depot/...#rev - action changelist (type)"
		int32 DashIdx = Line.Find(TEXT(" - "));
		if (DashIdx == INDEX_NONE) continue;

		FString DepotPart = Line.Left(DashIdx).TrimStartAndEnd();
		FString ActionPart = Line.RightChop(DashIdx + 3).TrimStartAndEnd();

		int32 HashIdx = DepotPart.Find(TEXT("#"));
		FString DepotPath = (HashIdx != INDEX_NONE) ? DepotPart.Left(HashIdx) : DepotPart;

		TArray<FString> ActionTokens;
		ActionPart.ParseIntoArrayWS(ActionTokens);
		FString Action = ActionTokens.Num() > 0 ? ActionTokens[0] : TEXT("edit");

		FParsedOpenedLine Entry;
		Entry.DepotPath = DepotPath;
		Entry.Action = Action;
		Entry.bIsLocked = Line.Contains(TEXT("*locked*"));
		ParsedLines.Add(MoveTemp(Entry));
		DepotPathsToResolve.AddUnique(DepotPath);
	}

	TMap<FString, FString> DepotToLocal;
	if (DepotPathsToResolve.Num() > 0)
	{
		BatchResolveDepotPaths(DepotPathsToResolve, DepotToLocal);
	}

	for (const FParsedOpenedLine& Entry : ParsedLines)
	{
		const FString* ResolvedPath = DepotToLocal.Find(Entry.DepotPath);
		FString LocalPath = ResolvedPath ? *ResolvedPath : Entry.DepotPath;

		FVcsFileState State;
		State.LocalFilePath = LocalPath;
		State.RelativeFilePath = LocalPath;
		FPaths::MakePathRelativeTo(State.RelativeFilePath, *FPaths::ProjectDir());
		State.Status = ParseP4Action(Entry.Action);
		State.bIsSelected = true;
		State.bIsLocked = Entry.bIsLocked;

		if (FPaths::FileExists(State.LocalFilePath))
		{
			State.FileSize = IFileManager::Get().FileSize(*State.LocalFilePath);
			State.ModificationTime = IFileManager::Get().GetTimeStamp(*State.LocalFilePath);
		}

		Result.Add(State);
	}

	return Result;
}

FVcsDiffResult FPerforceVcsProvider::GetDiff(const FString& InFilePath)
{
	FVcsDiffResult Result;
	Result.FilePath = InFilePath;

	FString Ext = FPaths::GetExtension(InFilePath).ToLower();
	if (Ext == TEXT("uasset") || Ext == TEXT("umap") || Ext == TEXT("png") || Ext == TEXT("fbx"))
	{
		Result.bIsBinary = true;
		Result.bSuccess = true;
		Result.ErrorMessage = TEXT("Binary asset: Visual property comparison available.");
		return Result;
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	if (RunP4Command(FString::Printf(TEXT("diff -du \"%s\""), *InFilePath), StdOut, StdErr, ReturnCode, 15))
	{
		Result.RawDiffText = StdOut;
		Result.bSuccess = true;
	}

	return Result;
}

bool FPerforceVcsProvider::Submit(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError, FString& OutCommitId)
{
	if (InFiles.Num() == 0)
	{
		OutError = TEXT("No files selected.");
		return false;
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;

	FString QuotedFiles;
	for (const FString& File : InFiles)
	{
		QuotedFiles += FString::Printf(TEXT("\"%s\" "), *File);
	}

	// Submit via p4 submit -d "description"
	FString CleanDesc = InDescription.Replace(TEXT("\""), TEXT("\\\""));
	FString Command = FString::Printf(TEXT("submit -d \"%s\" %s"), *CleanDesc, *QuotedFiles);

	if (!RunP4Command(Command, StdOut, StdErr, ReturnCode, 30) || ReturnCode != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	// Extract changelist number from output (e.g. Change 12345 submitted.)
	int32 ChangeIdx = StdOut.Find(TEXT("Change "));
	if (ChangeIdx != INDEX_NONE)
	{
		int32 SpaceIdx = StdOut.Find(TEXT(" "), ESearchCase::IgnoreCase, ESearchDir::FromStart, ChangeIdx + 7);
		if (SpaceIdx != INDEX_NONE)
		{
			OutCommitId = StdOut.Mid(ChangeIdx + 7, SpaceIdx - (ChangeIdx + 7));
		}
	}

	// Log session to memory.md
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Perforce");
	LogEntry.BranchOrChangelist = OutCommitId.IsEmpty() ? P4Client : OutCommitId;
	LogEntry.Action = TEXT("Submit");
	for (const FString& File : InFiles)
	{
		LogEntry.Files.Add(FPaths::GetCleanFilename(File));
	}
	LogEntry.Description = InDescription;
	LogEntry.Result = FString::Printf(TEXT("Success (changelist %s)"), *OutCommitId);
	LogEntry.Conflicts = TEXT("none");

	FVcsMemoryLogger::Get().LogSession(LogEntry);
	return true;
}

bool FPerforceVcsProvider::Revert(const TArray<FString>& InFiles, FString& OutError)
{
	if (InFiles.Num() == 0) return false;

	FString QuotedFiles;
	for (const FString& File : InFiles)
	{
		QuotedFiles += FString::Printf(TEXT("\"%s\" "), *File);
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bSuccess = RunP4Command(TEXT("revert ") + QuotedFiles, StdOut, StdErr, ReturnCode, 15);
	if (!bSuccess || ReturnCode != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Perforce");
	LogEntry.BranchOrChangelist = P4Client;
	LogEntry.Action = TEXT("Revert");
	for (const FString& File : InFiles)
	{
		LogEntry.Files.Add(FPaths::GetCleanFilename(File));
	}
	LogEntry.Description = TEXT("Reverted Perforce changelist");
	LogEntry.Result = TEXT("Success");
	FVcsMemoryLogger::Get().LogSession(LogEntry);

	return true;
}

TArray<FVcsHistoryEntry> FPerforceVcsProvider::GetHistory(const FString& InFilePath, int32 MaxCount)
{
	TArray<FVcsHistoryEntry> Result;
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	FString Command = InFilePath.IsEmpty() ? FString::Printf(TEXT("changes -m %d -l"), MaxCount) : FString::Printf(TEXT("changes -m %d -l \"%s\""), MaxCount, *InFilePath);

	if (RunP4Command(Command, StdOut, StdErr, ReturnCode, 15) && ReturnCode == 0)
	{
		TArray<FString> Lines;
		StdOut.ParseIntoArrayLines(Lines, false);
		// Parse Change <num> on <date> by <user>@<client> '<desc>'
		for (const FString& Line : Lines)
		{
			if (Line.StartsWith(TEXT("Change ")))
			{
				TArray<FString> Tokens;
				Line.ParseIntoArrayWS(Tokens);
				if (Tokens.Num() >= 6)
				{
					FVcsHistoryEntry Entry;
					Entry.RevisionId = Tokens[1];
					Entry.ShortRevisionId = Tokens[1];
					Entry.Author = Tokens[5];
					Entry.Message = Line;
					Result.Add(Entry);
				}
			}
		}
	}
	return Result;
}

bool FPerforceVcsProvider::Sync(FString& OutMessage)
{
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bSuccess = RunP4Command(TEXT("sync"), StdOut, StdErr, ReturnCode, 60);
	OutMessage = StdOut + (StdErr.IsEmpty() ? TEXT("") : TEXT("\n") + StdErr);

	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Perforce");
	LogEntry.BranchOrChangelist = P4Client;
	LogEntry.Action = TEXT("Sync");
	LogEntry.Description = TEXT("p4 sync");
	LogEntry.Result = bSuccess ? TEXT("Success") : TEXT("Failed");
	FVcsMemoryLogger::Get().LogSession(LogEntry);

	return bSuccess && ReturnCode == 0;
}

bool FPerforceVcsProvider::Lock(const TArray<FString>& InFiles, FString& OutError)
{
	FString Quoted;
	for (const FString& F : InFiles) Quoted += FString::Printf(TEXT("\"%s\" "), *F);
	FString StdOut, StdErr;
	int32 Ret = 0;
	return RunP4Command(TEXT("lock ") + Quoted, StdOut, StdErr, Ret, 15) && Ret == 0;
}

bool FPerforceVcsProvider::Unlock(const TArray<FString>& InFiles, FString& OutError)
{
	FString Quoted;
	for (const FString& F : InFiles) Quoted += FString::Printf(TEXT("\"%s\" "), *F);
	FString StdOut, StdErr;
	int32 Ret = 0;
	return RunP4Command(TEXT("unlock ") + Quoted, StdOut, StdErr, Ret, 15) && Ret == 0;
}

bool FPerforceVcsProvider::Shelve(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError)
{
	FString StdOut, StdErr;
	int32 Ret = 0;
	FString SafeDescription = InDescription.IsEmpty() ? TEXT("UE-VCS-Pro Shelved Changes") : InDescription;

	// In P4, shelve opened files: p4 shelve [files] or p4 shelve
	FString Command = TEXT("shelve -f");
	if (InFiles.Num() > 0)
	{
		for (const FString& F : InFiles)
		{
			Command += FString::Printf(TEXT(" \"%s\""), *F);
		}
	}

	bool bSuccess = RunP4Command(Command, StdOut, StdErr, Ret, 30);
	if (!bSuccess || Ret != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	// Auto-log to memory.md
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Perforce");
	LogEntry.BranchOrChangelist = P4Client;
	LogEntry.Action = TEXT("Shelve");
	for (const FString& File : InFiles)
	{
		LogEntry.Files.Add(FPaths::GetCleanFilename(File));
	}
	LogEntry.Description = SafeDescription;
	LogEntry.Result = TEXT("Success (Shelved in P4)");
	LogEntry.Conflicts = TEXT("none");

	FVcsMemoryLogger::Get().LogSession(LogEntry);
	return true;
}

bool FPerforceVcsProvider::Unshelve(const FString& InShelveIdOrName, FString& OutError)
{
	if (InShelveIdOrName.IsEmpty())
	{
		OutError = TEXT("Perforce unshelve requires a valid Changelist number (e.g. 12345).");
		return false;
	}

	FString StdOut, StdErr;
	int32 Ret = 0;
	FString Command = FString::Printf(TEXT("unshelve -s %s"), *InShelveIdOrName);

	bool bSuccess = RunP4Command(Command, StdOut, StdErr, Ret, 30);
	if (!bSuccess || Ret != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	// Auto-log to memory.md
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Perforce");
	LogEntry.BranchOrChangelist = P4Client;
	LogEntry.Action = TEXT("Unshelve");
	LogEntry.Description = FString::Printf(TEXT("Unshelved changelist %s"), *InShelveIdOrName);
	LogEntry.Result = TEXT("Success");
	LogEntry.Conflicts = TEXT("none");

	FVcsMemoryLogger::Get().LogSession(LogEntry);
	return true;
}

bool FPerforceVcsProvider::DumpRevisionToFile(const FString& InFilePath, const FString& InRevision, const FString& OutTempFilePath, FString& OutError)
{
	if (!bIsInitialized && !Initialize())
	{
		OutError = TEXT("Perforce is not initialized.");
		return false;
	}

	const FString RevSpec = InRevision.IsEmpty() ? TEXT("#have") : (InRevision.StartsWith(TEXT("#")) || InRevision.StartsWith(TEXT("@")) ? InRevision : (TEXT("#") + InRevision));
	const FString PartPath = FVcsProcessHelper::CreateUniqueTempFilePath(TEXT("P4Print"), TEXT(".tmp"));

	FString StdOut, StdErr;
	int32 Ret = 0;
	const FString Cmd = FString::Printf(TEXT("print -q -o \"%s\" \"%s%s\""), *PartPath, *InFilePath, *RevSpec);
	if (!RunP4Command(Cmd, StdOut, StdErr, Ret, 60) || Ret != 0 || !FPaths::FileExists(PartPath))
	{
		IFileManager::Get().Delete(*PartPath, false, true);
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	if (!IFileManager::Get().Move(*OutTempFilePath, *PartPath, true, true))
	{
		IFileManager::Get().Delete(*PartPath, false, true);
		OutError = FString::Printf(TEXT("Failed to finalize Perforce exported revision at %s"), *OutTempFilePath);
		return false;
	}

	return FPaths::FileExists(OutTempFilePath);
}

TArray<FVcsShelveEntry> FPerforceVcsProvider::GetShelvedChanges()
{
	TArray<FVcsShelveEntry> Shelves;
	if (!bIsInitialized && !Initialize())
	{
		return Shelves;
	}

	FString StdOut, StdErr;
	int32 Ret = 0;
	FString Cmd = P4Client.IsEmpty()
		? TEXT("-ztag changes -s shelved -m 50")
		: FString::Printf(TEXT("-ztag changes -s shelved -c \"%s\" -m 50"), *P4Client);

	if (!RunP4Command(Cmd, StdOut, StdErr, Ret, 15) || Ret != 0)
	{
		return Shelves;
	}

	TArray<FString> Lines;
	StdOut.ParseIntoArrayLines(Lines, false);
	FVcsShelveEntry Current;
	bool bInRecord = false;

	auto FlushRecord = [&]()
	{
		if (bInRecord && !Current.Id.IsEmpty())
		{
			Shelves.Add(Current);
		}
		Current = FVcsShelveEntry();
		bInRecord = false;
	};

	for (const FString& RawLine : Lines)
	{
		FString Line = RawLine.TrimEnd();
		if (Line.IsEmpty())
		{
			FlushRecord();
			continue;
		}
		if (Line.StartsWith(TEXT("... change ")))
		{
			bInRecord = true;
			Current.Id = Line.RightChop(11).TrimStartAndEnd();
			Current.Name = FString::Printf(TEXT("CL %s"), *Current.Id);
		}
		else if (Line.StartsWith(TEXT("... time ")))
		{
			const int64 UnixSec = FCString::Atoi64(*Line.RightChop(9).TrimStartAndEnd());
			Current.Date = FDateTime::FromUnixTimestamp(UnixSec);
		}
		else if (Line.StartsWith(TEXT("... desc ")))
		{
			Current.Description = Line.RightChop(9).TrimStartAndEnd();
		}
	}
	FlushRecord();

	return Shelves;
}

TArray<FString> FPerforceVcsProvider::GetShelveFiles(const FString& InShelveId)
{
	TArray<FString> Files;
	if (InShelveId.IsEmpty())
	{
		return Files;
	}

	FString StdOut, StdErr;
	int32 Ret = 0;
	if (RunP4Command(FString::Printf(TEXT("-ztag describe -s -S %s"), *InShelveId), StdOut, StdErr, Ret, 15) && Ret == 0)
	{
		TArray<FString> Lines;
		StdOut.ParseIntoArrayLines(Lines, true);
		for (const FString& Line : Lines)
		{
			if (Line.StartsWith(TEXT("... depotFile")))
			{
				int32 SpaceIdx = Line.Find(TEXT(" "), ESearchCase::CaseSensitive, ESearchDir::FromStart, 4);
				if (SpaceIdx != INDEX_NONE)
				{
					Files.Add(Line.RightChop(SpaceIdx + 1).TrimStartAndEnd());
				}
			}
		}
	}
	return Files;
}

bool FPerforceVcsProvider::DropShelve(const FString& InShelveId, FString& OutError)
{
	if (InShelveId.IsEmpty())
	{
		OutError = TEXT("Perforce changelist ID is required.");
		return false;
	}
	FString StdOut, StdErr;
	int32 Ret = 0;
	if (!RunP4Command(FString::Printf(TEXT("shelve -d -c %s"), *InShelveId), StdOut, StdErr, Ret, 15) || Ret != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}
	return true;
}

bool FPerforceVcsProvider::ApplyShelve(const FString& InShelveId, FString& OutError)
{
	return Unshelve(InShelveId, OutError);
}

TMap<FString, FString> FPerforceVcsProvider::GetLockedFiles()
{
	TMap<FString, FString> Locks;
	if (!bIsInitialized && !Initialize())
	{
		return Locks;
	}

	FString StdOut, StdErr;
	int32 Ret = 0;
	if (!RunP4Command(TEXT("-ztag opened -a"), StdOut, StdErr, Ret, 15) || Ret != 0)
	{
		return Locks;
	}

	TArray<FString> Lines;
	StdOut.ParseIntoArrayLines(Lines, false);
	FString CurrentDepot, CurrentUser, CurrentClient;
	bool bLocked = false;

	auto FlushRecord = [&]()
	{
		if (bLocked && !CurrentDepot.IsEmpty() && !CurrentUser.IsEmpty())
		{
			Locks.Add(CurrentDepot, CurrentUser);
		}
		CurrentDepot.Empty();
		CurrentUser.Empty();
		CurrentClient.Empty();
		bLocked = false;
	};

	for (const FString& RawLine : Lines)
	{
		FString Line = RawLine.TrimEnd();
		if (Line.IsEmpty())
		{
			FlushRecord();
			continue;
		}
		if (Line.StartsWith(TEXT("... depotFile "))) CurrentDepot = Line.RightChop(14).TrimStartAndEnd();
		else if (Line.StartsWith(TEXT("... user "))) CurrentUser = Line.RightChop(9).TrimStartAndEnd();
		else if (Line.StartsWith(TEXT("... client "))) CurrentClient = Line.RightChop(11).TrimStartAndEnd();
		else if (Line.StartsWith(TEXT("... ourLock")) || Line.StartsWith(TEXT("... otherLock"))) bLocked = true;
	}
	FlushRecord();

	return Locks;
}

FVcsProviderCapabilities FPerforceVcsProvider::GetCapabilities() const
{
	FVcsProviderCapabilities Caps;
	Caps.bSupportsBranches = false;
	Caps.bSupportsBranchManagement = false;
	Caps.bSupportsShelving = bIsInitialized;
	Caps.bSupportsShelfBrowsing = bIsInitialized;
	Caps.bSupportsLocking = bIsInitialized;
	Caps.bSupportsRevisionDump = bIsInitialized;
	Caps.bSupportsPush = false;
	Caps.bSupportsSafeSync = false;
	Caps.bSupportsNamedChangelists = bIsInitialized;
	Caps.bSupportsWorldPartitionReview = true;
	return Caps;
}

TArray<FVcsNamedChangelist> FPerforceVcsProvider::GetNamedChangelists()
{
	TArray<FVcsNamedChangelist> Result;
	if (!bIsInitialized && !Initialize())
	{
		return Result;
	}

	FString StdOut, StdErr;
	int32 Ret = 0;
	FString Cmd = P4Client.IsEmpty()
		? TEXT("-ztag changes -s pending")
		: FString::Printf(TEXT("-ztag changes -s pending -c \"%s\""), *P4Client);

	if (!RunP4Command(Cmd, StdOut, StdErr, Ret, 15) || Ret != 0)
	{
		return Result;
	}

	TArray<FString> Lines;
	StdOut.ParseIntoArrayLines(Lines, false);
	FVcsNamedChangelist Current;
	bool bInRecord = false;

	auto FlushRecord = [&]()
	{
		if (bInRecord && !Current.Id.IsEmpty())
		{
			Result.Add(Current);
		}
		Current = FVcsNamedChangelist();
		bInRecord = false;
	};

	for (const FString& RawLine : Lines)
	{
		FString Line = RawLine.TrimEnd();
		if (Line.IsEmpty())
		{
			FlushRecord();
			continue;
		}
		if (Line.StartsWith(TEXT("... change ")))
		{
			bInRecord = true;
			Current.Id = Line.RightChop(11).TrimStartAndEnd();
		}
		else if (Line.StartsWith(TEXT("... desc ")))
		{
			Current.Description = Line.RightChop(9).TrimStartAndEnd();
		}
	}
	FlushRecord();

	return Result;
}

bool FPerforceVcsProvider::CreateNamedChangelist(const FString& InDescription, FString& OutChangelistId, FString& OutError)
{
	if (!bIsInitialized && !Initialize())
	{
		OutError = TEXT("Perforce is not initialized.");
		return false;
	}

	FString Spec = FString::Printf(
		TEXT("Change: new\nClient: %s\nUser: %s\nStatus: new\nDescription:\n\t%s\n"),
		*P4Client,
		*P4User,
		*InDescription.Replace(TEXT("\n"), TEXT("\n\t"))
	);

	const FString SpecFile = FVcsProcessHelper::CreateUniqueTempFilePath(TEXT("P4ChangeSpec"), TEXT(".txt"));
	if (!FFileHelper::SaveStringToFile(Spec, *SpecFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutError = TEXT("Failed to write Perforce changelist spec.");
		return false;
	}

	TArray<uint8> OutBytes;
	FString StdErr;
	int32 Ret = 0;
	const bool bOk = FVcsProcessHelper::RunProcessBinary(P4ExecutablePath, TEXT("change -i"), FPaths::ProjectDir(), OutBytes, StdErr, Ret, 15, nullptr, nullptr, nullptr, nullptr, SpecFile);
	IFileManager::Get().Delete(*SpecFile, false, true);

	if (!bOk || Ret != 0)
	{
		OutError = StdErr;
		return false;
	}

	FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(OutBytes.GetData()), OutBytes.Num());
	FString OutStr(Converter.Length(), Converter.Get());
	TArray<FString> Tokens;
	OutStr.ParseIntoArrayWS(Tokens);
	if (Tokens.Num() >= 2 && Tokens[0] == TEXT("Change"))
	{
		OutChangelistId = Tokens[1];
	}
	return !OutChangelistId.IsEmpty();
}

bool FPerforceVcsProvider::MoveFilesToChangelist(const TArray<FString>& InFiles, const FString& InChangelistId, FString& OutError)
{
	if (InFiles.Num() == 0 || InChangelistId.IsEmpty())
	{
		OutError = TEXT("Files and changelist ID are required.");
		return false;
	}

	FString Quoted;
	for (const FString& F : InFiles)
	{
		Quoted += FString::Printf(TEXT("\"%s\" "), *F);
	}

	FString StdOut, StdErr;
	int32 Ret = 0;
	if (!RunP4Command(FString::Printf(TEXT("reopen -c %s %s"), *InChangelistId, *Quoted), StdOut, StdErr, Ret, 15) || Ret != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}
	return true;
}

bool FPerforceVcsProvider::SubmitNamedChangelist(const FString& InChangelistId, FString& OutError, FString& OutCommitId)
{
	if (InChangelistId.IsEmpty())
	{
		OutError = TEXT("Changelist ID is required.");
		return false;
	}

	FString StdOut, StdErr;
	int32 Ret = 0;
	if (!RunP4Command(FString::Printf(TEXT("submit -c %s"), *InChangelistId), StdOut, StdErr, Ret, 60) || Ret != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}
	OutCommitId = InChangelistId;
	return true;
}

