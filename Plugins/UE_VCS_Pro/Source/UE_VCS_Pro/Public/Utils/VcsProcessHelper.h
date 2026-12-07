// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Utility class for executing external CLI processes (such as git, p4, cm, svn) safely and capturing outputs.
 */
class UE_VCS_PRO_API FVcsProcessHelper
{
public:
	/**
	 * Run a CLI command synchronously on the calling thread (recommended to be called within background tasks).
	 * Enforces TimeoutSeconds and optional cancellation flag.
	 */
	static bool RunProcess(
		const FString& Executable,
		const FString& Arguments,
		const FString& WorkingDirectory,
		FString& OutStdOut,
		FString& OutStdErr,
		int32& OutReturnCode,
		int32 TimeoutSeconds = 60,
		const TMap<FString, FString>* EnvOverrides = nullptr,
		const TAtomic<bool>* CancelFlag = nullptr,
		bool* OutTimedOut = nullptr,
		bool* OutCancelled = nullptr
	);

	/**
	 * Run a CLI command and capture raw stdout bytes (binary-safe, no shell redirection).
	 */
	static bool RunProcessBinary(
		const FString& Executable,
		const FString& Arguments,
		const FString& WorkingDirectory,
		TArray<uint8>& OutStdOutBytes,
		FString& OutStdErr,
		int32& OutReturnCode,
		int32 TimeoutSeconds = 60,
		const TMap<FString, FString>* EnvOverrides = nullptr,
		const TAtomic<bool>* CancelFlag = nullptr,
		bool* OutTimedOut = nullptr,
		bool* OutCancelled = nullptr,
		const FString& StdInFilePath = FString()
	);

	/**
	 * Run a CLI command and stream stdout directly to a binary file on disk without shell redirection.
	 * Writes to a temporary file first and only moves into OutFilePath if the process succeeds.
	 */
	static bool RunProcessToFile(
		const FString& Executable,
		const FString& Arguments,
		const FString& WorkingDirectory,
		const FString& OutFilePath,
		FString& OutStdErr,
		int32& OutReturnCode,
		int32 TimeoutSeconds = 60,
		const TMap<FString, FString>* EnvOverrides = nullptr,
		const TAtomic<bool>* CancelFlag = nullptr,
		bool* OutTimedOut = nullptr,
		bool* OutCancelled = nullptr,
		const FString& StdInFilePath = FString()
	);

	/**
	 * Create a unique temporary file path under Saved/UEVCSPro/<SubDir> (or system temp if project dir unavailable).
	 */
	static FString CreateUniqueTempFilePath(
		const FString& Prefix,
		const FString& Extension = TEXT(".tmp"),
		const FString& SubDir = TEXT("Temp")
	);

	/**
	 * Find full path to executable if available on system PATH
	 */
	static FString FindExecutable(const FString& ExeName);
};
