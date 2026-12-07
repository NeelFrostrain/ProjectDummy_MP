// Copyright CyronicStudio. All Rights Reserved.

#include "Utils/VcsMergeHelper.h"
#include "Utils/VcsProcessHelper.h"
#include "Core/VcsMemoryLogger.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"

bool FVcsMergeHelper::LaunchExternalMergeTool(
	const FString& BaseFile,
	const FString& LocalFile,
	const FString& RemoteFile,
	const FString& MergedFile)
{
	// Check for P4Merge
	FString P4MergeExe = FVcsProcessHelper::FindExecutable(TEXT("p4merge.exe"));
	if (FPaths::FileExists(P4MergeExe))
	{
		FString Args = FString::Printf(TEXT("\"%s\" \"%s\" \"%s\" \"%s\""), *BaseFile, *LocalFile, *RemoteFile, *MergedFile);
		FProcHandle Proc = FPlatformProcess::CreateProc(*P4MergeExe, *Args, true, false, false, nullptr, 0, nullptr, nullptr, nullptr);
		return Proc.IsValid();
	}

	// Check for Beyond Compare
	FString BCompExe = FVcsProcessHelper::FindExecutable(TEXT("BComp.exe"));
	if (FPaths::FileExists(BCompExe))
	{
		FString Args = FString::Printf(TEXT("\"%s\" \"%s\" /base=\"%s\" /output=\"%s\""), *LocalFile, *RemoteFile, *BaseFile, *MergedFile);
		FProcHandle Proc = FPlatformProcess::CreateProc(*BCompExe, *Args, true, false, false, nullptr, 0, nullptr, nullptr, nullptr);
		return Proc.IsValid();
	}

	// Check for VS Code
	FString CodeExe = FVcsProcessHelper::FindExecutable(TEXT("code.exe"));
	if (FPaths::FileExists(CodeExe))
	{
		FString Args = FString::Printf(TEXT("--merge \"%s\" \"%s\" \"%s\" \"%s\""), *LocalFile, *RemoteFile, *BaseFile, *MergedFile);
		FProcHandle Proc = FPlatformProcess::CreateProc(*CodeExe, *Args, true, false, false, nullptr, 0, nullptr, nullptr, nullptr);
		return Proc.IsValid();
	}

	// Fallback to git mergetool if Git provider
	FString GitExe = FVcsProcessHelper::FindExecutable(TEXT("git.exe"));
	FString OutStdOut, OutStdErr;
	int32 ReturnCode = 0;
	return FVcsProcessHelper::RunProcess(GitExe, FString::Printf(TEXT("mergetool --no-prompt \"%s\""), *MergedFile), FPaths::ProjectDir(), OutStdOut, OutStdErr, ReturnCode, 60);
}

bool FVcsMergeHelper::ResolveAcceptMine(TSharedPtr<IVcsProvider> Provider, const FString& FilePath, FString& OutError)
{
	if (!Provider.IsValid()) return false;

	if (Provider->GetBackendType() == EVcsBackendType::Git)
	{
		FString GitExe = FVcsProcessHelper::FindExecutable(TEXT("git.exe"));
		FString StdOut, StdErr;
		int32 Ret = 0;
		bool bSuccess = FVcsProcessHelper::RunProcess(GitExe, FString::Printf(TEXT("checkout --ours -- \"%s\""), *FilePath), FPaths::ProjectDir(), StdOut, StdErr, Ret, 10);
		if (bSuccess && Ret == 0)
		{
			FVcsProcessHelper::RunProcess(GitExe, FString::Printf(TEXT("add -- \"%s\""), *FilePath), FPaths::ProjectDir(), StdOut, StdErr, Ret, 10);

			FVcsSessionLogEntry LogEntry;
			LogEntry.Timestamp = FDateTime::Now();
			LogEntry.BackendName = TEXT("Git");
			LogEntry.Action = TEXT("Conflict Resolved");
			LogEntry.Files.Add(FPaths::GetCleanFilename(FilePath));
			LogEntry.Description = TEXT("Resolved conflict using 'Accept Mine' (ours)");
			LogEntry.Result = TEXT("Success");
			FVcsMemoryLogger::Get().LogSession(LogEntry);
			return true;
		}
		OutError = StdErr;
		return false;
	}

	OutError = TEXT("Accept Mine not implemented for this provider");
	return false;
}

bool FVcsMergeHelper::ResolveAcceptTheirs(TSharedPtr<IVcsProvider> Provider, const FString& FilePath, FString& OutError)
{
	if (!Provider.IsValid()) return false;

	if (Provider->GetBackendType() == EVcsBackendType::Git)
	{
		FString GitExe = FVcsProcessHelper::FindExecutable(TEXT("git.exe"));
		FString StdOut, StdErr;
		int32 Ret = 0;
		bool bSuccess = FVcsProcessHelper::RunProcess(GitExe, FString::Printf(TEXT("checkout --theirs -- \"%s\""), *FilePath), FPaths::ProjectDir(), StdOut, StdErr, Ret, 10);
		if (bSuccess && Ret == 0)
		{
			FVcsProcessHelper::RunProcess(GitExe, FString::Printf(TEXT("add -- \"%s\""), *FilePath), FPaths::ProjectDir(), StdOut, StdErr, Ret, 10);

			FVcsSessionLogEntry LogEntry;
			LogEntry.Timestamp = FDateTime::Now();
			LogEntry.BackendName = TEXT("Git");
			LogEntry.Action = TEXT("Conflict Resolved");
			LogEntry.Files.Add(FPaths::GetCleanFilename(FilePath));
			LogEntry.Description = TEXT("Resolved conflict using 'Accept Theirs' (theirs)");
			LogEntry.Result = TEXT("Success");
			FVcsMemoryLogger::Get().LogSession(LogEntry);
			return true;
		}
		OutError = StdErr;
		return false;
	}

	OutError = TEXT("Accept Theirs not implemented for this provider");
	return false;
}
