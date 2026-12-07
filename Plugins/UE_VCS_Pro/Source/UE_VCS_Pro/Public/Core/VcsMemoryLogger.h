// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/VcsTypes.h"

/**
 * Manages reading, appending, and querying the markdown-based process log (memory.md).
 * Designed to provide transparent project history and context for both human developers and AI assistants.
 */
class UE_VCS_PRO_API FVcsMemoryLogger
{
public:
	static FVcsMemoryLogger& Get();

	/** Gets the absolute disk path to memory.md */
	FString GetMemoryFilePath() const;

	/** Ensures memory.md exists and initializes header structure if new */
	bool EnsureMemoryFileExists();

	/** Appends a structured session entry to memory.md */
	bool LogSession(const FVcsSessionLogEntry& Entry);

	/** Reads the entire memory.md file content as text */
	FString ReadFullLog() const;

	/** Parses recent sessions from the log file */
	TArray<FVcsSessionLogEntry> ParseRecentSessions(int32 MaxCount = 5) const;

	/** Formats a session entry into Markdown string */
	static FString FormatSessionMarkdown(const FVcsSessionLogEntry& Entry);

private:
	FVcsMemoryLogger() = default;
	mutable FCriticalSection FileLock;
};
