// Copyright CyronicStudio. All Rights Reserved.

#include "Utils/VcsProcessHelper.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/ScopeLock.h"

namespace VcsProcessHelperInternal
{
	static FCriticalSection GEnvOverrideLock;

	static FString BytesToUtf8String(const TArray<uint8>& Bytes)
	{
		if (Bytes.Num() == 0)
		{
			return FString();
		}

		TArray<uint8> NullTerminated = Bytes;
		NullTerminated.Add(0);
		FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(NullTerminated.GetData()), NullTerminated.Num() - 1);
		return FString(Converter.Length(), Converter.Get());
	}

	static void DrainPipeBytes(void* ReadPipe, TArray<uint8>& OutBytes)
	{
		if (!ReadPipe)
		{
			return;
		}

		TArray<uint8> Chunk;
		while (FPlatformProcess::ReadPipeToArray(ReadPipe, Chunk) && Chunk.Num() > 0)
		{
			OutBytes.Append(Chunk);
			Chunk.Reset();
		}
	}

	static void DrainPipeToFile(void* ReadPipe, IFileHandle* FileHandle, bool& bWriteOk)
	{
		if (!ReadPipe || !FileHandle || !bWriteOk)
		{
			return;
		}

		TArray<uint8> Chunk;
		while (FPlatformProcess::ReadPipeToArray(ReadPipe, Chunk) && Chunk.Num() > 0)
		{
			if (!FileHandle->Write(Chunk.GetData(), Chunk.Num()))
			{
				bWriteOk = false;
				break;
			}
			Chunk.Reset();
		}
	}

	static bool RunProcessInternal(
		const FString& Executable,
		const FString& Arguments,
		const FString& WorkingDirectory,
		TArray<uint8>* OutStdOutBytes,
		IFileHandle* OutStdOutFile,
		bool& bOutFileWriteOk,
		FString& OutStdErr,
		int32& OutReturnCode,
		int32 TimeoutSeconds,
		const TMap<FString, FString>* EnvOverrides,
		const TAtomic<bool>* CancelFlag,
		bool* OutTimedOut,
		bool* OutCancelled,
		const FString& StdInFilePath)
	{
		if (OutTimedOut) *OutTimedOut = false;
		if (OutCancelled) *OutCancelled = false;
		OutReturnCode = -1;
		bOutFileWriteOk = true;

		if (CancelFlag && CancelFlag->Load())
		{
			if (OutCancelled) *OutCancelled = true;
			OutStdErr = TEXT("Operation cancelled before process start.");
			return false;
		}

		FString PlatformExecutable = Executable;
		FPaths::NormalizeFilename(PlatformExecutable);
		FPaths::MakePlatformFilename(PlatformExecutable);

		FString PlatformWorkingDir = WorkingDirectory;
		if (!PlatformWorkingDir.IsEmpty())
		{
			FPaths::NormalizeFilename(PlatformWorkingDir);
			FPaths::MakePlatformFilename(PlatformWorkingDir);
		}

		TArray<uint8> StdInBytes;
		if (!StdInFilePath.IsEmpty())
		{
			if (!FFileHelper::LoadFileToArray(StdInBytes, *StdInFilePath))
			{
				OutStdErr = FString::Printf(TEXT("Failed to read stdin file: %s"), *StdInFilePath);
				return false;
			}
		}

		void* StdOutRead = nullptr;
		void* StdOutWrite = nullptr;
		void* StdErrRead = nullptr;
		void* StdErrWrite = nullptr;
		void* StdInRead = nullptr;
		void* StdInWrite = nullptr;

		if (!FPlatformProcess::CreatePipe(StdOutRead, StdOutWrite))
		{
			OutStdErr = TEXT("Failed to create stdout pipe.");
			return false;
		}

		if (!FPlatformProcess::CreatePipe(StdErrRead, StdErrWrite))
		{
			FPlatformProcess::ClosePipe(StdOutRead, StdOutWrite);
			OutStdErr = TEXT("Failed to create stderr pipe.");
			return false;
		}

		if (!StdInFilePath.IsEmpty())
		{
			if (!FPlatformProcess::CreatePipe(StdInRead, StdInWrite, true))
			{
				FPlatformProcess::ClosePipe(StdOutRead, StdOutWrite);
				FPlatformProcess::ClosePipe(StdErrRead, StdErrWrite);
				OutStdErr = TEXT("Failed to create stdin pipe.");
				return false;
			}
		}

		FProcHandle ProcHandle;
		{
			TMap<FString, FString> SavedEnv;
			FScopeLock EnvLock(&GEnvOverrideLock);

			if (EnvOverrides && EnvOverrides->Num() > 0)
			{
				for (const TPair<FString, FString>& Pair : *EnvOverrides)
				{
					SavedEnv.Add(Pair.Key, FPlatformMisc::GetEnvironmentVariable(*Pair.Key));
					FPlatformMisc::SetEnvironmentVar(*Pair.Key, *Pair.Value);
				}
			}

			ProcHandle = FPlatformProcess::CreateProc(
				*PlatformExecutable,
				*Arguments,
				false,
				true,
				true,
				nullptr,
				0,
				PlatformWorkingDir.IsEmpty() ? nullptr : *PlatformWorkingDir,
				StdOutWrite,
				StdInRead,
				StdErrWrite
			);

			if (SavedEnv.Num() > 0)
			{
				for (const TPair<FString, FString>& Pair : SavedEnv)
				{
					FPlatformMisc::SetEnvironmentVar(*Pair.Key, *Pair.Value);
				}
			}
		}

		if (!ProcHandle.IsValid())
		{
			FPlatformProcess::ClosePipe(StdOutRead, StdOutWrite);
			FPlatformProcess::ClosePipe(StdErrRead, StdErrWrite);
			if (StdInRead || StdInWrite)
			{
				FPlatformProcess::ClosePipe(StdInRead, StdInWrite);
			}
			OutStdErr = FString::Printf(TEXT("Failed to launch process: %s"), *PlatformExecutable);
			return false;
		}

		if (StdInWrite)
		{
			if (StdInBytes.Num() > 0)
			{
				FPlatformProcess::WritePipe(StdInWrite, StdInBytes.GetData(), StdInBytes.Num());
			}
			FPlatformProcess::ClosePipe(StdInRead, StdInWrite);
			StdInRead = nullptr;
			StdInWrite = nullptr;
		}

		TArray<uint8> StdErrBytes;
		const double StartTime = FPlatformTime::Seconds();
		bool bTimedOut = false;
		bool bCancelled = false;

		while (FPlatformProcess::IsProcRunning(ProcHandle))
		{
			if (OutStdOutFile)
			{
				DrainPipeToFile(StdOutRead, OutStdOutFile, bOutFileWriteOk);
			}
			else if (OutStdOutBytes)
			{
				DrainPipeBytes(StdOutRead, *OutStdOutBytes);
			}

			DrainPipeBytes(StdErrRead, StdErrBytes);

			if (CancelFlag && CancelFlag->Load())
			{
				bCancelled = true;
				FPlatformProcess::TerminateProc(ProcHandle, true);
				break;
			}

			if (TimeoutSeconds > 0 && (FPlatformTime::Seconds() - StartTime) >= static_cast<double>(TimeoutSeconds))
			{
				bTimedOut = true;
				FPlatformProcess::TerminateProc(ProcHandle, true);
				break;
			}

			FPlatformProcess::Sleep(0.01f);
		}

		if (bTimedOut || bCancelled)
		{
			FPlatformProcess::WaitForProc(ProcHandle);
		}

		// Final drain after process exits
		if (OutStdOutFile)
		{
			DrainPipeToFile(StdOutRead, OutStdOutFile, bOutFileWriteOk);
		}
		else if (OutStdOutBytes)
		{
			DrainPipeBytes(StdOutRead, *OutStdOutBytes);
		}
		DrainPipeBytes(StdErrRead, StdErrBytes);

		if (!bTimedOut && !bCancelled)
		{
			FPlatformProcess::GetProcReturnCode(ProcHandle, &OutReturnCode);
		}

		FPlatformProcess::CloseProc(ProcHandle);
		FPlatformProcess::ClosePipe(StdOutRead, StdOutWrite);
		FPlatformProcess::ClosePipe(StdErrRead, StdErrWrite);

		OutStdErr = BytesToUtf8String(StdErrBytes);

		if (bCancelled)
		{
			if (OutCancelled) *OutCancelled = true;
			if (!OutStdErr.IsEmpty()) OutStdErr += TEXT("\n");
			OutStdErr += TEXT("Process cancelled.");
			return false;
		}

		if (bTimedOut)
		{
			if (OutTimedOut) *OutTimedOut = true;
			if (!OutStdErr.IsEmpty()) OutStdErr += TEXT("\n");
			OutStdErr += FString::Printf(TEXT("Process timed out after %d second(s)."), TimeoutSeconds);
			return false;
		}

		return bOutFileWriteOk && (OutReturnCode == 0);
	}
}

bool FVcsProcessHelper::RunProcess(
	const FString& Executable,
	const FString& Arguments,
	const FString& WorkingDirectory,
	FString& OutStdOut,
	FString& OutStdErr,
	int32& OutReturnCode,
	int32 TimeoutSeconds,
	const TMap<FString, FString>* EnvOverrides,
	const TAtomic<bool>* CancelFlag,
	bool* OutTimedOut,
	bool* OutCancelled)
{
	TArray<uint8> StdOutBytes;
	bool bFileWriteOk = true;
	const bool bOk = VcsProcessHelperInternal::RunProcessInternal(
		Executable,
		Arguments,
		WorkingDirectory,
		&StdOutBytes,
		nullptr,
		bFileWriteOk,
		OutStdErr,
		OutReturnCode,
		TimeoutSeconds,
		EnvOverrides,
		CancelFlag,
		OutTimedOut,
		OutCancelled,
		FString()
	);

	OutStdOut = VcsProcessHelperInternal::BytesToUtf8String(StdOutBytes);
	return bOk;
}

bool FVcsProcessHelper::RunProcessBinary(
	const FString& Executable,
	const FString& Arguments,
	const FString& WorkingDirectory,
	TArray<uint8>& OutStdOutBytes,
	FString& OutStdErr,
	int32& OutReturnCode,
	int32 TimeoutSeconds,
	const TMap<FString, FString>* EnvOverrides,
	const TAtomic<bool>* CancelFlag,
	bool* OutTimedOut,
	bool* OutCancelled,
	const FString& StdInFilePath)
{
	OutStdOutBytes.Reset();
	bool bFileWriteOk = true;
	return VcsProcessHelperInternal::RunProcessInternal(
		Executable,
		Arguments,
		WorkingDirectory,
		&OutStdOutBytes,
		nullptr,
		bFileWriteOk,
		OutStdErr,
		OutReturnCode,
		TimeoutSeconds,
		EnvOverrides,
		CancelFlag,
		OutTimedOut,
		OutCancelled,
		StdInFilePath
	);
}

bool FVcsProcessHelper::RunProcessToFile(
	const FString& Executable,
	const FString& Arguments,
	const FString& WorkingDirectory,
	const FString& OutFilePath,
	FString& OutStdErr,
	int32& OutReturnCode,
	int32 TimeoutSeconds,
	const TMap<FString, FString>* EnvOverrides,
	const TAtomic<bool>* CancelFlag,
	bool* OutTimedOut,
	bool* OutCancelled,
	const FString& StdInFilePath)
{
	FString NormalizedOutFilePath = OutFilePath;
	FPaths::NormalizeFilename(NormalizedOutFilePath);
	FPaths::MakePlatformFilename(NormalizedOutFilePath);

	FString OutDir = FPaths::GetPath(NormalizedOutFilePath);
	if (!OutDir.IsEmpty())
	{
		IFileManager::Get().MakeDirectory(*OutDir, true);
	}

	const FString StagingPartPath = FString::Printf(
		TEXT("%s.%s.part"),
		*NormalizedOutFilePath,
		*FGuid::NewGuid().ToString(EGuidFormats::Digits)
	);

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	TUniquePtr<IFileHandle> FileHandle(PlatformFile.OpenWrite(*StagingPartPath));
	if (!FileHandle.IsValid())
	{
		OutReturnCode = -1;
		OutStdErr = FString::Printf(TEXT("Failed to open temporary output file: %s"), *StagingPartPath);
		return false;
	}

	bool bFileWriteOk = true;
	const bool bProcOk = VcsProcessHelperInternal::RunProcessInternal(
		Executable,
		Arguments,
		WorkingDirectory,
		nullptr,
		FileHandle.Get(),
		bFileWriteOk,
		OutStdErr,
		OutReturnCode,
		TimeoutSeconds,
		EnvOverrides,
		CancelFlag,
		OutTimedOut,
		OutCancelled,
		StdInFilePath
	);

	FileHandle.Reset();

	if (!bProcOk || !bFileWriteOk || OutReturnCode != 0)
	{
		IFileManager::Get().Delete(*StagingPartPath, false, true);
		if (!bFileWriteOk && OutStdErr.IsEmpty())
		{
			OutStdErr = TEXT("Failed while writing process output to temporary file.");
		}
		return false;
	}

	if (!IFileManager::Get().Move(*NormalizedOutFilePath, *StagingPartPath, true, true))
	{
		IFileManager::Get().Delete(*StagingPartPath, false, true);
		OutStdErr = FString::Printf(TEXT("Failed to finalize output file: %s"), *NormalizedOutFilePath);
		return false;
	}

	return FPaths::FileExists(NormalizedOutFilePath);
}

FString FVcsProcessHelper::CreateUniqueTempFilePath(
	const FString& Prefix,
	const FString& Extension,
	const FString& SubDir)
{
	FString BaseDir;
	if (!FPaths::ProjectIntermediateDir().IsEmpty())
	{
		BaseDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UEVCSPro"), SubDir);
	}
	else
	{
		BaseDir = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("UEVCSPro"), SubDir);
	}

	IFileManager::Get().MakeDirectory(*BaseDir, true);

	FString CleanExt = Extension;
	if (!CleanExt.IsEmpty() && !CleanExt.StartsWith(TEXT(".")))
	{
		CleanExt = TEXT(".") + CleanExt;
	}

	FString FilePath = FPaths::Combine(
		BaseDir,
		FString::Printf(TEXT("%s_%s%s"), *Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits), *CleanExt)
	);
	FPaths::NormalizeFilename(FilePath);
	FPaths::MakePlatformFilename(FilePath);
	return FilePath;
}

FString FVcsProcessHelper::FindExecutable(const FString& ExeName)
{
	if (FPaths::FileExists(ExeName))
	{
		FString Res = ExeName;
		FPaths::NormalizeFilename(Res);
		if (Res.EndsWith(TEXT("/cmd/git.exe"), ESearchCase::IgnoreCase))
		{
			FString BinVersion = Res.LeftChop(12) + TEXT("/bin/git.exe");
			if (FPaths::FileExists(BinVersion))
			{
				Res = BinVersion;
			}
		}
		FPaths::MakePlatformFilename(Res);
		return Res;
	}

#if PLATFORM_WINDOWS
	FString FormattedExe = ExeName;
	if (!FormattedExe.EndsWith(TEXT(".exe"), ESearchCase::IgnoreCase) && !FormattedExe.EndsWith(TEXT(".cmd"), ESearchCase::IgnoreCase) && !FormattedExe.EndsWith(TEXT(".bat"), ESearchCase::IgnoreCase))
	{
		FormattedExe += TEXT(".exe");
	}

	TArray<FString> SearchDirs;

	SearchDirs.Add(TEXT("D:\\Apps\\Git\\bin"));
	SearchDirs.Add(TEXT("D:\\Apps\\Git\\cmd"));
	SearchDirs.Add(TEXT("D:\\Applications\\Git\\bin"));
	SearchDirs.Add(TEXT("D:\\Applications\\Git\\cmd"));
	SearchDirs.Add(TEXT("C:\\Program Files\\Git\\bin"));
	SearchDirs.Add(TEXT("C:\\Program Files\\Git\\cmd"));
	SearchDirs.Add(TEXT("C:\\Program Files (x86)\\Git\\bin"));
	SearchDirs.Add(TEXT("C:\\Program Files (x86)\\Git\\cmd"));

	FString LocalAppData = FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
	if (!LocalAppData.IsEmpty())
	{
		SearchDirs.Add(FPaths::Combine(LocalAppData, TEXT("Programs/Git/bin")));
		SearchDirs.Add(FPaths::Combine(LocalAppData, TEXT("Programs/Git/cmd")));
		SearchDirs.Add(FPaths::Combine(LocalAppData, TEXT("Atlassian/SourceTree/git_local/bin")));
		SearchDirs.Add(FPaths::Combine(LocalAppData, TEXT("Atlassian/SourceTree/git_local/cmd")));
	}

	SearchDirs.Add(TEXT("C:\\Program Files\\Perforce"));
	SearchDirs.Add(TEXT("C:\\Program Files\\PlasticSCM5\\server"));
	SearchDirs.Add(TEXT("C:\\Program Files\\PlasticSCM5\\client"));

	FString PathEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("PATH"));
	TArray<FString> EnvDirs;
	PathEnv.ParseIntoArray(EnvDirs, TEXT(";"), true);
	SearchDirs.Append(EnvDirs);

	for (const FString& Dir : SearchDirs)
	{
		FString Candidate = FPaths::Combine(Dir, FormattedExe);
		FPaths::NormalizeFilename(Candidate);
		if (FPaths::FileExists(Candidate))
		{
			if (Candidate.EndsWith(TEXT("/cmd/git.exe"), ESearchCase::IgnoreCase))
			{
				FString BinCandidate = Candidate.LeftChop(12) + TEXT("/bin/git.exe");
				if (FPaths::FileExists(BinCandidate))
				{
					Candidate = BinCandidate;
				}
			}
			FPaths::MakePlatformFilename(Candidate);
			return Candidate;
		}
	}
#else
	FString PathEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("PATH"));
	TArray<FString> SearchDirs;
	PathEnv.ParseIntoArray(SearchDirs, TEXT(":"), true);
	SearchDirs.Add(TEXT("/usr/bin"));
	SearchDirs.Add(TEXT("/usr/local/bin"));

	for (const FString& Dir : SearchDirs)
	{
		FString Candidate = FPaths::Combine(Dir, ExeName);
		if (FPaths::FileExists(Candidate))
		{
			return Candidate;
		}
	}
#endif

	return ExeName;
}
