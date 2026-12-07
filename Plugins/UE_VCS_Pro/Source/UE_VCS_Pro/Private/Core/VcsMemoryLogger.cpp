// Copyright CyronicStudio. All Rights Reserved.

#include "Core/VcsMemoryLogger.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformFileManager.h"
#include "Interfaces/IPluginManager.h"

FVcsMemoryLogger& FVcsMemoryLogger::Get()
{
	static FVcsMemoryLogger Instance;
	return Instance;
}

FString FVcsMemoryLogger::GetMemoryFilePath() const
{
	// Priority 1: Plugin root directory
	TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UE_VCS_Pro"));
	if (Plugin.IsValid())
	{
		FString PluginMemoryPath = FPaths::Combine(Plugin->GetBaseDir(), TEXT("memory.md"));
		if (FPaths::FileExists(PluginMemoryPath))
		{
			return FPaths::ConvertRelativePathToFull(PluginMemoryPath);
		}
	}

	// Priority 2: Project Root memory.md
	FString ProjectRootMemory = FPaths::Combine(FPaths::ProjectDir(), TEXT("memory.md"));
	if (FPaths::FileExists(ProjectRootMemory))
	{
		return FPaths::ConvertRelativePathToFull(ProjectRootMemory);
	}

	// Priority 3: Saved directory
	FString SavedMemory = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UEVCSPro"), TEXT("memory.md"));
	if (Plugin.IsValid())
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(Plugin->GetBaseDir(), TEXT("memory.md")));
	}
	return FPaths::ConvertRelativePathToFull(SavedMemory);
}

bool FVcsMemoryLogger::EnsureMemoryFileExists()
{
	FScopeLock Lock(&FileLock);
	FString FilePath = GetMemoryFilePath();

	if (FPaths::FileExists(FilePath))
	{
		return true;
	}

	FString Directory = FPaths::GetPath(FilePath);
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	if (!PlatformFile.DirectoryExists(*Directory))
	{
		PlatformFile.CreateDirectoryTree(*Directory);
	}

	FString DefaultHeader = TEXT("# UE-VCS-Pro Memory Log\n\n")
		TEXT("> This file is auto-appended by the UE-VCS-Pro plugin after every submit, revert,\n")
		TEXT("> sync, or conflict event. It is plain Markdown so any AI assistant or teammate\n")
		TEXT("> can read it directly and instantly understand project history and open items.\n")
		TEXT("> Never overwrite past sessions — always append a new entry at the bottom.\n\n")
		TEXT("## Open Items\n")
		TEXT("- [ ] (none yet — populated automatically as work happens)\n\n")
		TEXT("---\n");

	return FFileHelper::SaveStringToFile(DefaultHeader, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8);
}

FString FVcsMemoryLogger::FormatSessionMarkdown(const FVcsSessionLogEntry& Entry)
{
	FString Output;
	FString TimeStr = Entry.Timestamp.ToString(TEXT("%Y-%m-%d %H:%M"));

	Output += FString::Printf(TEXT("\n## Session: %s\n"), *TimeStr);
	
	if (!Entry.BranchOrChangelist.IsEmpty())
	{
		Output += FString::Printf(TEXT("- Backend: %s (branch: %s)\n"), *Entry.BackendName, *Entry.BranchOrChangelist);
	}
	else
	{
		Output += FString::Printf(TEXT("- Backend: %s\n"), *Entry.BackendName);
	}

	Output += FString::Printf(TEXT("- Action: %s\n"), *Entry.Action);

	if (Entry.Files.Num() > 0)
	{
		Output += TEXT("- Files: ") + FString::Join(Entry.Files, TEXT(", ")) + TEXT("\n");
	}
	else
	{
		Output += TEXT("- Files: (none)\n");
	}

	if (!Entry.Description.IsEmpty())
	{
		// Clean description lines for single-line display or quote
		FString CleanDesc = Entry.Description.Replace(TEXT("\r\n"), TEXT(" ")).Replace(TEXT("\n"), TEXT(" "));
		Output += FString::Printf(TEXT("- Description: \"%s\"\n"), *CleanDesc);
	}

	if (Entry.RelatedAssets.Num() > 0)
	{
		Output += TEXT("- Related assets auto-included: ") + FString::Join(Entry.RelatedAssets, TEXT(", ")) + TEXT("\n");
	}
	else
	{
		Output += TEXT("- Related assets auto-included: none\n");
	}

	Output += FString::Printf(TEXT("- Conflicts: %s\n"), *Entry.Conflicts);
	Output += FString::Printf(TEXT("- Result: %s\n"), *Entry.Result);

	if (!Entry.Notes.IsEmpty())
	{
		Output += FString::Printf(TEXT("- Notes: %s\n"), *Entry.Notes);
	}

	return Output;
}

bool FVcsMemoryLogger::LogSession(const FVcsSessionLogEntry& Entry)
{
	FScopeLock Lock(&FileLock);
	EnsureMemoryFileExists();

	FString FilePath = GetMemoryFilePath();
	FString MarkdownEntry = FormatSessionMarkdown(Entry);

	// Append to file
	TArray<uint8> EntryData;
	FTCHARToUTF8 Converter(*MarkdownEntry);
	EntryData.Append(reinterpret_cast<const uint8*>(Converter.Get()), Converter.Length());

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	IFileHandle* Handle = PlatformFile.OpenWrite(*FilePath, true); // true for append
	if (Handle)
	{
		Handle->SeekFromEnd(0);
		bool bSuccess = Handle->Write(EntryData.GetData(), EntryData.Num());
		Handle->Flush();
		delete Handle;
		return bSuccess;
	}

	// Fallback to SaveStringToFile by reading and writing back
	FString ExistingContent;
	FFileHelper::LoadFileToString(ExistingContent, *FilePath);
	ExistingContent += MarkdownEntry;
	return FFileHelper::SaveStringToFile(ExistingContent, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8);
}


FString FVcsMemoryLogger::ReadFullLog() const
{
	FScopeLock Lock(&FileLock);
	FString FilePath = GetMemoryFilePath();
	FString Content;
	if (FPaths::FileExists(FilePath))
	{
		FFileHelper::LoadFileToString(Content, *FilePath);
	}
	return Content;
}

TArray<FVcsSessionLogEntry> FVcsMemoryLogger::ParseRecentSessions(int32 MaxCount) const
{
	TArray<FVcsSessionLogEntry> Result;
	FString Content = ReadFullLog();
	if (Content.IsEmpty())
	{
		return Result;
	}

	TArray<FString> Lines;
	Content.ParseIntoArrayLines(Lines, false);

	FVcsSessionLogEntry CurrentEntry;
	bool bInSession = false;

	for (int32 i = Lines.Num() - 1; i >= 0; --i)
	{
		const FString& Line = Lines[i].TrimStartAndEnd();

		if (Line.StartsWith(TEXT("## Session:")))
		{
			FString SessionStr = Line.RightChop(11).TrimStartAndEnd();
			FDateTime::Parse(SessionStr, CurrentEntry.Timestamp);
			Result.Add(CurrentEntry);
			if (Result.Num() >= MaxCount)
			{
				break;
			}
			CurrentEntry = FVcsSessionLogEntry();
			bInSession = false;
			continue;
		}

		if (Line.StartsWith(TEXT("- Backend:")))
		{
			FString BackendVal = Line.RightChop(10).TrimStartAndEnd();
			if (BackendVal.Contains(TEXT("(branch:")))
			{
				int32 BranchStart = BackendVal.Find(TEXT("(branch:"));
				CurrentEntry.BackendName = BackendVal.Left(BranchStart).TrimStartAndEnd();
				int32 BranchEnd = BackendVal.Find(TEXT(")"), ESearchCase::IgnoreCase, ESearchDir::FromStart, BranchStart);
				if (BranchEnd != INDEX_NONE)
				{
					CurrentEntry.BranchOrChangelist = BackendVal.Mid(BranchStart + 8, BranchEnd - (BranchStart + 8)).TrimStartAndEnd();
				}
			}
			else
			{
				CurrentEntry.BackendName = BackendVal;
			}
		}
		else if (Line.StartsWith(TEXT("- Action:")))
		{
			CurrentEntry.Action = Line.RightChop(9).TrimStartAndEnd();
		}
		else if (Line.StartsWith(TEXT("- Description:")))
		{
			FString Desc = Line.RightChop(14).TrimStartAndEnd();
			if (Desc.StartsWith(TEXT("\"")) && Desc.EndsWith(TEXT("\"")) && Desc.Len() >= 2)
			{
				Desc = Desc.Mid(1, Desc.Len() - 2);
			}
			CurrentEntry.Description = Desc;
		}
		else if (Line.StartsWith(TEXT("- Result:")))
		{
			CurrentEntry.Result = Line.RightChop(9).TrimStartAndEnd();
		}
		else if (Line.StartsWith(TEXT("- Conflicts:")))
		{
			CurrentEntry.Conflicts = Line.RightChop(12).TrimStartAndEnd();
		}
		else if (Line.StartsWith(TEXT("- Notes:")))
		{
			CurrentEntry.Notes = Line.RightChop(8).TrimStartAndEnd();
		}
	}

	return Result;
}
