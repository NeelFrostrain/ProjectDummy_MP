// Copyright CyronicStudio. All Rights Reserved.

#include "Providers/GitVcsProvider.h"
#include "Utils/VcsProcessHelper.h"
#include "Core/VcsMemoryLogger.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "HAL/FileManager.h"
#include "AssetRegistry/AssetRegistryModule.h"

FGitVcsProvider::FGitVcsProvider()
{
	GitExecutablePath = TEXT("git");
}

FName FGitVcsProvider::GetProviderName() const
{
	return FName("Git");
}

EVcsBackendType FGitVcsProvider::GetBackendType() const
{
	return EVcsBackendType::Git;
}

bool FGitVcsProvider::RunGitCommand(
	const FString& Arguments,
	FString& OutStdOut,
	FString& OutStdErr,
	int32& OutReturnCode,
	int32 TimeoutSeconds,
	const TMap<FString, FString>* EnvOverrides,
	const TAtomic<bool>* CancelFlag,
	bool* OutTimedOut,
	bool* OutCancelled) const
{
	FString WorkingDir = RepositoryRoot.IsEmpty() ? FPaths::ProjectDir() : RepositoryRoot;
	return FVcsProcessHelper::RunProcess(
		GitExecutablePath,
		Arguments,
		WorkingDir,
		OutStdOut,
		OutStdErr,
		OutReturnCode,
		TimeoutSeconds,
		EnvOverrides,
		CancelFlag,
		OutTimedOut,
		OutCancelled
	);
}

bool FGitVcsProvider::IsAvailable() const
{
	if (bExecutableChecked.Load())
	{
		return bExecutableAvailable.Load();
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	FString WorkingDir = FPaths::ProjectDir();
	
	const bool bRan = FVcsProcessHelper::RunProcess(GitExecutablePath, TEXT("--version"), WorkingDir, StdOut, StdErr, ReturnCode, 5);
	const bool bOk = bRan && ReturnCode == 0;
	bExecutableAvailable.Store(bOk);
	bExecutableChecked.Store(true);
	return bOk;
}

bool FGitVcsProvider::Initialize()
{
	return InitializeForDirectory(FPaths::ProjectDir());
}

bool FGitVcsProvider::InitializeForDirectory(const FString& InDirectory)
{
	// 1. Resolve git executable path
	GitExecutablePath = FVcsProcessHelper::FindExecutable(TEXT("git"));
	bExecutableChecked.Store(false);
	CachedUserName.Empty();

	FString TargetDir = InDirectory.IsEmpty() ? FPaths::ProjectDir() : InDirectory;
	FPaths::NormalizeDirectoryName(TargetDir);
	if (!TargetDir.EndsWith(TEXT("/")))
	{
		TargetDir += TEXT("/");
	}
	RepositoryRoot = TargetDir;

	// 2. Discover repository root
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bSuccess = RunGitCommand(TEXT("rev-parse --show-toplevel"), StdOut, StdErr, ReturnCode, 10);

	if (bSuccess && ReturnCode == 0)
	{
		bExecutableAvailable.Store(true);
		bExecutableChecked.Store(true);

		RepositoryRoot = StdOut.TrimStartAndEnd();
		RepositoryRoot.ReplaceInline(TEXT("\r"), TEXT(""));
		RepositoryRoot.ReplaceInline(TEXT("\n"), TEXT(""));
		FPaths::NormalizeDirectoryName(RepositoryRoot);
		if (!RepositoryRoot.EndsWith(TEXT("/")))
		{
			RepositoryRoot += TEXT("/");
		}

		FString UserOut, UserErr;
		int32 UserRc = 0;
		if (RunGitCommand(TEXT("config user.name"), UserOut, UserErr, UserRc, 5) && UserRc == 0)
		{
			CachedUserName = UserOut.TrimStartAndEnd();
		}

		bIsInitialized = true;
		return true;
	}

	bIsInitialized = false;
	return false;
}

FVcsStatus FGitVcsProvider::GetStatus()
{
	FVcsStatus Status;
	TArray<FVcsFileState> UnusedFiles;
	GetRepositorySnapshot(Status, UnusedFiles);
	return Status;
}

EVcsFileStatus FGitVcsProvider::ParsePorcelainStatusCode(const FString& Code) const
{
	if (Code == TEXT("??")) return EVcsFileStatus::Untracked;
	if (Code.Contains(TEXT("U")) || Code == TEXT("AA") || Code == TEXT("DD")) return EVcsFileStatus::Conflicted;
	if (Code.Contains(TEXT("A"))) return EVcsFileStatus::Added;
	if (Code.Contains(TEXT("M"))) return EVcsFileStatus::Modified;
	if (Code.Contains(TEXT("D"))) return EVcsFileStatus::Deleted;
	if (Code.Contains(TEXT("R"))) return EVcsFileStatus::Renamed;
	return EVcsFileStatus::Modified;
}

FString FGitVcsProvider::GetRelativePathToRepo(const FString& InFilePath) const
{
	FString BaseDir = RepositoryRoot.EndsWith(TEXT("/")) ? RepositoryRoot : (RepositoryRoot + TEXT("/"));
	FString CleanPath = InFilePath;

	if (CleanPath.StartsWith(TEXT("/Game/")) || CleanPath.StartsWith(TEXT("/Engine/")) || CleanPath.StartsWith(TEXT("/Plugin/")))
	{
		FString DiskPath;
		if (FPackageName::TryConvertLongPackageNameToFilename(CleanPath, DiskPath, TEXT(".uasset")))
		{
			CleanPath = DiskPath;
		}
	}

	FPaths::NormalizeFilename(CleanPath);

	if (FPaths::IsRelative(CleanPath))
	{
		FString RepoRelativeCandidate = FPaths::ConvertRelativePathToFull(BaseDir, CleanPath);
		FPaths::NormalizeFilename(RepoRelativeCandidate);
		FString ProjectRelativeCandidate = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), CleanPath);
		FPaths::NormalizeFilename(ProjectRelativeCandidate);

		if (FPaths::FileExists(RepoRelativeCandidate) || !FPaths::FileExists(ProjectRelativeCandidate))
		{
			CleanPath = RepoRelativeCandidate;
		}
		else
		{
			CleanPath = ProjectRelativeCandidate;
		}
	}

	FPaths::MakePathRelativeTo(CleanPath, *BaseDir);
	FPaths::NormalizeFilename(CleanPath);
	return CleanPath;
}

TArray<FVcsFileState> FGitVcsProvider::GetPendingChanges()
{
	FVcsStatus UnusedStatus;
	TArray<FVcsFileState> Files;
	GetRepositorySnapshot(UnusedStatus, Files);
	return Files;
}

bool FGitVcsProvider::GetRepositorySnapshot(FVcsStatus& OutStatus, TArray<FVcsFileState>& OutPendingFiles)
{
	OutStatus = FVcsStatus();
	OutStatus.BackendType = EVcsBackendType::Git;
	OutStatus.BackendName = TEXT("Git");
	OutStatus.RepoRoot = RepositoryRoot;
	OutStatus.UserName = CachedUserName;
	OutStatus.bIsAvailable = IsAvailable();
	OutPendingFiles.Reset();

	if (!bIsInitialized && !Initialize())
	{
		return false;
	}

	OutStatus.RepoRoot = RepositoryRoot;
	OutStatus.UserName = CachedUserName;

	TArray<uint8> StatusBytes;
	FString StdErr;
	int32 ReturnCode = 0;

	// Single consolidated machine-readable status query (branch, upstream, ahead/behind, staged/unstaged, renames, conflicts, untracked)
	if (!FVcsProcessHelper::RunProcessBinary(GitExecutablePath, TEXT("status --porcelain=v2 --branch -z -uall"), RepositoryRoot, StatusBytes, StdErr, ReturnCode, 20) || ReturnCode != 0)
	{
		return false;
	}

	TArray<FString> Tokens;
	{
		int32 Start = 0;
		for (int32 i = 0; i <= StatusBytes.Num(); ++i)
		{
			if (i == StatusBytes.Num() || StatusBytes[i] == 0)
			{
				const int32 Len = i - Start;
				if (Len > 0)
				{
					FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(StatusBytes.GetData() + Start), Len);
					Tokens.Add(FString(Converter.Length(), Converter.Get()));
				}
				Start = i + 1;
			}
		}
	}

	auto SplitSpaceLimited = [](const FString& Line, int32 MaxFieldsBeforeTail, TArray<FString>& OutFields, FString& OutTail) -> bool
	{
		OutFields.Reset();
		int32 Pos = 0;
		const int32 Len = Line.Len();
		for (int32 FieldIdx = 0; FieldIdx < MaxFieldsBeforeTail; ++FieldIdx)
		{
			while (Pos < Len && Line[Pos] == ' ')
			{
				++Pos;
			}
			if (Pos >= Len)
			{
				return false;
			}
			int32 NextSpace = Line.Find(TEXT(" "), ESearchCase::CaseSensitive, ESearchDir::FromStart, Pos);
			if (NextSpace == INDEX_NONE)
			{
				return false;
			}
			OutFields.Add(Line.Mid(Pos, NextSpace - Pos));
			Pos = NextSpace + 1;
		}
		if (Pos >= Len)
		{
			return false;
		}
		OutTail = Line.Mid(Pos);
		return true;
	};

	auto PopulateFileMetadata = [this](FVcsFileState& State)
	{
		FPaths::NormalizeFilename(State.RelativeFilePath);
		State.LocalFilePath = FPaths::Combine(RepositoryRoot, State.RelativeFilePath);
		FPaths::NormalizeFilename(State.LocalFilePath);
		State.bIsSelected = true;

		if (FPaths::FileExists(State.LocalFilePath))
		{
			State.FileSize = IFileManager::Get().FileSize(*State.LocalFilePath);
			State.ModificationTime = IFileManager::Get().GetTimeStamp(*State.LocalFilePath);
		}

		FString NormalizedRel = State.RelativeFilePath;
		int32 ContentIdx = NormalizedRel.Find(TEXT("Content/"));
		if (ContentIdx != INDEX_NONE)
		{
			FString SubContent = NormalizedRel.RightChop(ContentIdx + 8);
			FString SubDir = FPaths::GetPath(SubContent);
			FString PackageName = TEXT("/Game/") + SubDir + (SubDir.IsEmpty() ? TEXT("") : TEXT("/")) + FPaths::GetBaseFilename(SubContent);
			State.AssetPath = PackageName;

			FString Ext = FPaths::GetExtension(SubContent).ToLower();
			if (Ext == TEXT("uasset"))
			{
				FString BaseName = FPaths::GetBaseFilename(SubContent);
				if (BaseName.StartsWith(TEXT("BP_"))) State.AssetClass = FName("Blueprint");
				else if (BaseName.StartsWith(TEXT("M_")) || BaseName.StartsWith(TEXT("MI_"))) State.AssetClass = FName("Material");
				else if (BaseName.StartsWith(TEXT("T_"))) State.AssetClass = FName("Texture");
				else if (BaseName.StartsWith(TEXT("SM_"))) State.AssetClass = FName("StaticMesh");
				else if (BaseName.StartsWith(TEXT("SK_"))) State.AssetClass = FName("SkeletalMesh");
				else if (BaseName.StartsWith(TEXT("WBP_"))) State.AssetClass = FName("WidgetBlueprint");
				else State.AssetClass = FName("UAsset");

				if (SubContent.Contains(TEXT("__ExternalActors__/"), ESearchCase::IgnoreCase) || SubContent.Contains(TEXT("__ExternalObjects__/"), ESearchCase::IgnoreCase))
				{
					State.AssetClass = FName("ExternalActor");
					if (State.ExtraInfo.IsEmpty())
					{
						State.ExtraInfo = TEXT("OFPA Actor");
					}
				}
			}
			else if (Ext == TEXT("umap"))
			{
				State.AssetClass = FName("World");
			}
		}
		else
		{
			FString Ext = FPaths::GetExtension(NormalizedRel).ToLower();
			if (Ext == TEXT("cpp") || Ext == TEXT("h") || Ext == TEXT("cs")) State.AssetClass = FName("C++ Code");
			else if (Ext == TEXT("ini")) State.AssetClass = FName("Config");
			else if (Ext == TEXT("json")) State.AssetClass = FName("JSON");
			else if (Ext == TEXT("md")) State.AssetClass = FName("Markdown");
			else State.AssetClass = FName("File");
		}
	};

	TArray<FString> Fields;
	FString TailPath;

	for (int32 i = 0; i < Tokens.Num(); ++i)
	{
		const FString& Token = Tokens[i];
		if (Token.IsEmpty())
		{
			continue;
		}

		if (Token.StartsWith(TEXT("# branch.head ")))
		{
			OutStatus.CurrentBranch = Token.RightChop(14).TrimStartAndEnd();
		}
		else if (Token.StartsWith(TEXT("# branch.upstream ")))
		{
			OutStatus.ServerUrl = Token.RightChop(18).TrimStartAndEnd();
		}
		else if (Token.StartsWith(TEXT("# branch.ab ")))
		{
			FString AbStr = Token.RightChop(12).TrimStartAndEnd();
			TArray<FString> AbParts;
			AbStr.ParseIntoArrayWS(AbParts);
			for (const FString& Part : AbParts)
			{
				if (Part.StartsWith(TEXT("+")))
				{
					OutStatus.CommitsAhead = FCString::Atoi(*Part.RightChop(1));
				}
				else if (Part.StartsWith(TEXT("-")))
				{
					OutStatus.CommitsBehind = FCString::Atoi(*Part.RightChop(1));
				}
			}
		}
		else if (Token.StartsWith(TEXT("1 ")))
		{
			// 1 <XY> <sub> <mH> <mI> <mW> <hH> <hI> <path>
			if (SplitSpaceLimited(Token, 8, Fields, TailPath) && Fields.Num() >= 2 && Fields[1].Len() >= 2)
			{
				const TCHAR X = Fields[1][0];
				const TCHAR Y = Fields[1][1];
				FVcsFileState State;
				State.RelativeFilePath = TailPath;
				State.bHasStagedChanges = (X != '.');
				State.bHasUnstagedChanges = (Y != '.');
				State.bIsStaged = State.bHasStagedChanges;
				if (State.IsPartiallyStaged())
				{
					State.ExtraInfo = TEXT("Staged + Unstaged");
				}
				FString PorcCode;
				PorcCode.AppendChar(X == '.' ? ' ' : X);
				PorcCode.AppendChar(Y == '.' ? ' ' : Y);
				State.Status = ParsePorcelainStatusCode(PorcCode.TrimStartAndEnd());
				PopulateFileMetadata(State);
				OutPendingFiles.Add(MoveTemp(State));
			}
		}
		else if (Token.StartsWith(TEXT("2 ")))
		{
			// 2 <XY> <sub> <mH> <mI> <mW> <hH> <hI> <X><score> <path>\0<origPath>
			if (SplitSpaceLimited(Token, 9, Fields, TailPath) && Fields.Num() >= 2 && Fields[1].Len() >= 2)
			{
				const TCHAR X = Fields[1][0];
				const TCHAR Y = Fields[1][1];
				FVcsFileState State;
				State.RelativeFilePath = TailPath;
				if ((i + 1) < Tokens.Num())
				{
					State.OldRelativeFilePath = Tokens[++i];
					FPaths::NormalizeFilename(State.OldRelativeFilePath);
				}
				State.bHasStagedChanges = (X != '.');
				State.bHasUnstagedChanges = (Y != '.');
				State.bIsStaged = State.bHasStagedChanges;
				State.Status = EVcsFileStatus::Renamed;
				State.ExtraInfo = State.IsPartiallyStaged() ? TEXT("Staged + Unstaged") : State.OldRelativeFilePath;
				PopulateFileMetadata(State);
				OutPendingFiles.Add(MoveTemp(State));
			}
		}
		else if (Token.StartsWith(TEXT("u ")))
		{
			// u <XY> <sub> <m1> <m2> <m3> <mW> <h1> <h2> <h3> <path>
			if (SplitSpaceLimited(Token, 10, Fields, TailPath) && Fields.Num() >= 2)
			{
				OutStatus.bHasConflicts = true;
				FVcsFileState State;
				State.RelativeFilePath = TailPath;
				State.Status = EVcsFileStatus::Conflicted;
				State.bHasUnstagedChanges = true;
				PopulateFileMetadata(State);
				OutPendingFiles.Add(MoveTemp(State));
			}
		}
		else if (Token.StartsWith(TEXT("? ")))
		{
			FVcsFileState State;
			State.RelativeFilePath = Token.RightChop(2);
			State.Status = EVcsFileStatus::Untracked;
			State.bHasUnstagedChanges = true;
			PopulateFileMetadata(State);
			OutPendingFiles.Add(MoveTemp(State));
		}
	}

	return true;
}

void FGitVcsProvider::ParseDiffOutput(const FString& RawDiff, FVcsDiffResult& OutResult) const
{
	TArray<FString> Lines;
	RawDiff.ParseIntoArrayLines(Lines, false);

	int32 OldLine = 0;
	int32 NewLine = 0;
	bool bInHunk = false;

	for (const FString& Line : Lines)
	{
		if (Line.StartsWith(TEXT("diff --git")) ||
			Line.StartsWith(TEXT("index ")) ||
			Line.StartsWith(TEXT("--- ")) ||
			Line.StartsWith(TEXT("+++ ")) ||
			Line.StartsWith(TEXT("old mode ")) ||
			Line.StartsWith(TEXT("new mode ")) ||
			Line.StartsWith(TEXT("deleted file mode ")) ||
			Line.StartsWith(TEXT("new file mode ")) ||
			Line.StartsWith(TEXT("similarity index ")) ||
			Line.StartsWith(TEXT("rename from ")) ||
			Line.StartsWith(TEXT("rename to ")) ||
			Line.StartsWith(TEXT("Binary files ")))
		{
			continue;
		}

		if (Line.StartsWith(TEXT("@@")))
		{
			bInHunk = true;
			FVcsDiffLine DiffLine;
			DiffLine.LineType = EVcsDiffLineType::Header;
			DiffLine.Content = Line;

			// Parse hunk header: @@ -OldStart[,OldCount] +NewStart[,NewCount] @@ [FunctionContext]
			int32 SecondAt = Line.Find(TEXT("@@"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 2);
			if (SecondAt != INDEX_NONE)
			{
				FString HunkInfo = Line.Mid(2, SecondAt - 2).TrimStartAndEnd();
				int32 MinusIdx = HunkInfo.Find(TEXT("-"));
				int32 PlusIdx = HunkInfo.Find(TEXT("+"));

				if (MinusIdx != INDEX_NONE)
				{
					FString OldPart = HunkInfo.Mid(MinusIdx + 1);
					int32 SpaceIdx = OldPart.Find(TEXT(" "));
					if (SpaceIdx != INDEX_NONE) OldPart = OldPart.Left(SpaceIdx);
					int32 CommaIdx = OldPart.Find(TEXT(","));
					FString OldStartStr = (CommaIdx != INDEX_NONE) ? OldPart.Left(CommaIdx) : OldPart;
					OldLine = FCString::Atoi(*OldStartStr);
				}

				if (PlusIdx != INDEX_NONE)
				{
					FString NewPart = HunkInfo.Mid(PlusIdx + 1);
					int32 SpaceIdx = NewPart.Find(TEXT(" "));
					if (SpaceIdx != INDEX_NONE) NewPart = NewPart.Left(SpaceIdx);
					int32 CommaIdx = NewPart.Find(TEXT(","));
					FString NewStartStr = (CommaIdx != INDEX_NONE) ? NewPart.Left(CommaIdx) : NewPart;
					NewLine = FCString::Atoi(*NewStartStr);
				}
			}

			OutResult.DiffLines.Add(DiffLine);
		}
		else if (bInHunk)
		{
			if (Line.StartsWith(TEXT("+")))
			{
				FVcsDiffLine DiffLine;
				DiffLine.LineType = EVcsDiffLineType::Added;
				DiffLine.NewLineNumber = NewLine++;
				DiffLine.OldLineNumber = -1;
				DiffLine.Content = Line.RightChop(1);
				OutResult.DiffLines.Add(DiffLine);
			}
			else if (Line.StartsWith(TEXT("-")))
			{
				FVcsDiffLine DiffLine;
				DiffLine.LineType = EVcsDiffLineType::Removed;
				DiffLine.OldLineNumber = OldLine++;
				DiffLine.NewLineNumber = -1;
				DiffLine.Content = Line.RightChop(1);
				OutResult.DiffLines.Add(DiffLine);
			}
			else if (Line.StartsWith(TEXT("\\ No newline at end of file")))
			{
				continue;
			}
			else
			{
				FVcsDiffLine DiffLine;
				DiffLine.LineType = EVcsDiffLineType::Unchanged;
				DiffLine.OldLineNumber = OldLine++;
				DiffLine.NewLineNumber = NewLine++;
				DiffLine.Content = Line.StartsWith(TEXT(" ")) ? Line.RightChop(1) : Line;
				OutResult.DiffLines.Add(DiffLine);
			}
		}
	}
}

FVcsDiffResult FGitVcsProvider::GetDiff(const FString& InFilePath)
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
	FString RelativePath = GetRelativePathToRepo(InFilePath);

	FString Command = FString::Printf(TEXT("diff HEAD -- \"%s\""), *RelativePath);
	if (!RunGitCommand(Command, StdOut, StdErr, ReturnCode, 15))
	{
		// Fallback without HEAD (e.g. initial commit or untracked)
		RunGitCommand(FString::Printf(TEXT("diff -- \"%s\""), *RelativePath), StdOut, StdErr, ReturnCode, 15);
	}

	Result.RawDiffText = StdOut;
	Result.bSuccess = (ReturnCode == 0);
	ParseDiffOutput(StdOut, Result);

	// If git diff produced no lines (e.g. brand new untracked file), load local content as added lines
	if (Result.DiffLines.Num() == 0 && !Result.bIsBinary && FPaths::FileExists(InFilePath))
	{
		FString Content;
		if (FFileHelper::LoadFileToString(Content, *InFilePath))
		{
			TArray<FString> FileLines;
			Content.ParseIntoArrayLines(FileLines, false);
			if (FileLines.Num() > 0)
			{
				FVcsDiffLine HeaderLine;
				HeaderLine.LineType = EVcsDiffLineType::Header;
				HeaderLine.Content = FString::Printf(TEXT("@@ -0,0 +1,%d @@ (New File)"), FileLines.Num());
				Result.DiffLines.Add(HeaderLine);

				int32 LineNum = 1;
				for (const FString& LineStr : FileLines)
				{
					FVcsDiffLine DiffLine;
					DiffLine.LineType = EVcsDiffLineType::Added;
					DiffLine.NewLineNumber = LineNum++;
					DiffLine.OldLineNumber = -1;
					DiffLine.Content = LineStr;
					Result.DiffLines.Add(DiffLine);
				}
				Result.bSuccess = true;
			}
		}
	}

	return Result;
}

namespace GitVcsInternal
{
	static TArray<FString> SplitNullDelimitedUtf8(const TArray<uint8>& Bytes)
	{
		TArray<FString> Tokens;
		int32 Start = 0;
		for (int32 i = 0; i <= Bytes.Num(); ++i)
		{
			if (i == Bytes.Num() || Bytes[i] == 0)
			{
				const int32 Len = i - Start;
				if (Len > 0)
				{
					FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(Bytes.GetData() + Start), Len);
					Tokens.Add(FString(Converter.Length(), Converter.Get()));
				}
				Start = i + 1;
			}
		}
		return Tokens;
	}

	static FString QuotePath(const FString& Path)
	{
		FString Escaped = Path;
		Escaped.ReplaceInline(TEXT("\""), TEXT("\\\""));
		return FString::Printf(TEXT("\"%s\""), *Escaped);
	}

	static bool WritePathspecFile(const TArray<FString>& RelPaths, FString& OutTempFilePath, FString& OutError)
	{
		OutTempFilePath = FVcsProcessHelper::CreateUniqueTempFilePath(TEXT("GitPaths"), TEXT(".txt"));
		FString Joined;
		for (const FString& Path : RelPaths)
		{
			Joined += Path + TEXT("\n");
		}
		if (!FFileHelper::SaveStringToFile(Joined, *OutTempFilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutError = FString::Printf(TEXT("Failed to write temporary pathspec file: %s"), *OutTempFilePath);
			return false;
		}
		return true;
	}

	static bool IsGitLfsPointerBytes(const TArray<uint8>& Bytes)
	{
		if (Bytes.Num() == 0 || Bytes.Num() > 1024)
		{
			return false;
		}
		FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
		FString Text(Converter.Length(), Converter.Get());
		return Text.StartsWith(TEXT("version https://git-lfs.github.com/spec/v1")) && Text.Contains(TEXT("oid sha256:"));
	}
}

bool FGitVcsProvider::Submit(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError, FString& OutCommitId)
{
	if (!bIsInitialized && !Initialize())
	{
		OutError = TEXT("Git repository is not initialized.");
		return false;
	}

	if (InFiles.Num() == 0)
	{
		OutError = TEXT("No files selected for commit.");
		return false;
	}

	if (InDescription.TrimStartAndEnd().IsEmpty())
	{
		OutError = TEXT("Commit description cannot be empty.");
		return false;
	}

	// Collect rename sources from git status -z so both sides of a rename are included
	TMap<FString, FString> RenameNewToOld;
	{
		TArray<uint8> StatusBytes;
		FString StatusErr;
		int32 StatusRc = 0;
		if (FVcsProcessHelper::RunProcessBinary(GitExecutablePath, TEXT("status --porcelain=v1 -z -uall"), RepositoryRoot, StatusBytes, StatusErr, StatusRc, 15) && StatusRc == 0)
		{
			TArray<FString> Tokens = GitVcsInternal::SplitNullDelimitedUtf8(StatusBytes);
			for (int32 i = 0; i < Tokens.Num(); ++i)
			{
				const FString& Entry = Tokens[i];
				if (Entry.Len() < 4)
				{
					continue;
				}
				const TCHAR X = Entry[0];
				const TCHAR Y = Entry[1];
				if ((X == 'R' || X == 'C' || Y == 'R' || Y == 'C') && (i + 1) < Tokens.Num())
				{
					FString NewPath = Entry.RightChop(3);
					FPaths::NormalizeFilename(NewPath);
					FString OldPath = Tokens[++i];
					FPaths::NormalizeFilename(OldPath);
					RenameNewToOld.Add(NewPath, OldPath);
				}
			}
		}
	}

	// 1. Separate existing files on disk from deleted files (including rename old paths)
	TArray<FString> ExistingRelPaths;
	TArray<FString> DeletedRelPaths;
	TArray<FString> AllCommittedRelPaths;

	for (const FString& File : InFiles)
	{
		FString RelPath = GetRelativePathToRepo(File);
		FPaths::NormalizeFilename(RelPath);
		AllCommittedRelPaths.AddUnique(RelPath);

		FString FullPath = FPaths::Combine(RepositoryRoot, RelPath);
		if (FPaths::FileExists(FullPath))
		{
			ExistingRelPaths.AddUnique(RelPath);
		}
		else
		{
			DeletedRelPaths.AddUnique(RelPath);
		}

		if (const FString* OldRenamePath = RenameNewToOld.Find(RelPath))
		{
			AllCommittedRelPaths.AddUnique(*OldRenamePath);
			FString OldFullPath = FPaths::Combine(RepositoryRoot, *OldRenamePath);
			if (!FPaths::FileExists(OldFullPath))
			{
				DeletedRelPaths.AddUnique(*OldRenamePath);
			}
		}
	}

	// 2. Prepare an isolated temporary index file so unrelated staged changes are never committed
	const FString TempIndexPath = FVcsProcessHelper::CreateUniqueTempFilePath(TEXT("GitIndex"), TEXT(".idx"));
	IFileManager::Get().Delete(*TempIndexPath, false, true);

	TMap<FString, FString> TempIndexEnv;
	TempIndexEnv.Add(TEXT("GIT_INDEX_FILE"), TempIndexPath);

	auto CleanupTempIndex = [&TempIndexPath]()
	{
		IFileManager::Get().Delete(*TempIndexPath, false, true);
	};

	FString StdOut, StdErr;
	int32 ReturnCode = 0;

	// Check whether HEAD exists (false on unborn branch)
	const bool bHasHead = RunGitCommand(TEXT("rev-parse --verify HEAD"), StdOut, StdErr, ReturnCode, 10) && ReturnCode == 0;
	if (bHasHead)
	{
		StdOut.Empty();
		StdErr.Empty();
		if (!RunGitCommand(TEXT("read-tree HEAD"), StdOut, StdErr, ReturnCode, 15, &TempIndexEnv) || ReturnCode != 0)
		{
			CleanupTempIndex();
			OutError = FString::Printf(TEXT("Failed to initialize isolated staging index: %s"), *(StdErr.IsEmpty() ? StdOut : StdErr));
			return false;
		}
	}

	// 3. Stage existing modified/added/renamed-to files into isolated index
	if (ExistingRelPaths.Num() > 0)
	{
		FString TempAddFile;
		if (!GitVcsInternal::WritePathspecFile(ExistingRelPaths, TempAddFile, OutError))
		{
			CleanupTempIndex();
			return false;
		}

		FString AddCommand = FString::Printf(TEXT("add -f --pathspec-from-file=%s"), *GitVcsInternal::QuotePath(TempAddFile));
		StdOut.Empty();
		StdErr.Empty();
		const bool bAddSuccess = RunGitCommand(AddCommand, StdOut, StdErr, ReturnCode, 60, &TempIndexEnv);
		IFileManager::Get().Delete(*TempAddFile, false, true);

		if (!bAddSuccess || ReturnCode != 0)
		{
			CleanupTempIndex();
			OutError = FString::Printf(TEXT("Git add failed: %s"), *(StdErr.IsEmpty() ? StdOut : StdErr));
			return false;
		}
	}

	// 4. Stage deleted / renamed-from files into isolated index
	if (DeletedRelPaths.Num() > 0)
	{
		FString TempRmFile;
		if (!GitVcsInternal::WritePathspecFile(DeletedRelPaths, TempRmFile, OutError))
		{
			CleanupTempIndex();
			return false;
		}

		FString RmCommand = FString::Printf(TEXT("rm --cached --ignore-unmatch --pathspec-from-file=%s"), *GitVcsInternal::QuotePath(TempRmFile));
		StdOut.Empty();
		StdErr.Empty();
		const bool bRmSuccess = RunGitCommand(RmCommand, StdOut, StdErr, ReturnCode, 60, &TempIndexEnv);
		IFileManager::Get().Delete(*TempRmFile, false, true);

		if (!bRmSuccess || ReturnCode != 0)
		{
			CleanupTempIndex();
			OutError = FString::Printf(TEXT("Git rm failed: %s"), *(StdErr.IsEmpty() ? StdOut : StdErr));
			return false;
		}
	}

	// 5. Write commit message to unique temporary file and commit using isolated index
	const FString TempCommitMsgFile = FVcsProcessHelper::CreateUniqueTempFilePath(TEXT("CommitMsg"), TEXT(".txt"));
	if (!FFileHelper::SaveStringToFile(InDescription, *TempCommitMsgFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		CleanupTempIndex();
		OutError = FString::Printf(TEXT("Failed to write commit message file: %s"), *TempCommitMsgFile);
		return false;
	}

	FString CommitCommand = FString::Printf(TEXT("commit -F %s"), *GitVcsInternal::QuotePath(TempCommitMsgFile));
	StdOut.Empty();
	StdErr.Empty();
	const bool bCommitOk = RunGitCommand(CommitCommand, StdOut, StdErr, ReturnCode, 60, &TempIndexEnv);
	IFileManager::Get().Delete(*TempCommitMsgFile, false, true);
	CleanupTempIndex();

	if (!bCommitOk || ReturnCode != 0)
	{
		OutError = FString::Printf(TEXT("Git commit failed: %s %s"), *StdErr, *StdOut).TrimStartAndEnd();
		return false;
	}

	// 6. Update ONLY the committed paths in the real index so unrelated staged files stay staged
	{
		FString TempResetFile;
		FString ResetWriteErr;
		if (GitVcsInternal::WritePathspecFile(AllCommittedRelPaths, TempResetFile, ResetWriteErr))
		{
			FString ResetOut, ResetErr;
			int32 ResetRc = 0;
			RunGitCommand(
				FString::Printf(TEXT("reset -q HEAD --pathspec-from-file=%s"), *GitVcsInternal::QuotePath(TempResetFile)),
				ResetOut,
				ResetErr,
				ResetRc,
				30
			);
			IFileManager::Get().Delete(*TempResetFile, false, true);
		}
	}

	// 7. Get new commit hash
	StdOut.Empty();
	if (RunGitCommand(TEXT("rev-parse --short HEAD"), StdOut, StdErr, ReturnCode, 5) && ReturnCode == 0)
	{
		OutCommitId = StdOut.TrimStartAndEnd();
	}

	// 8. Auto-log to memory.md
	FVcsStatus Status = GetStatus();
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Git");
	LogEntry.BranchOrChangelist = Status.CurrentBranch;
	LogEntry.Action = TEXT("Submit");
	for (const FString& File : InFiles)
	{
		LogEntry.Files.Add(FPaths::GetCleanFilename(File));
	}
	LogEntry.Description = InDescription;
	LogEntry.Result = FString::Printf(TEXT("Success (commit %s)"), *OutCommitId);
	LogEntry.Conflicts = TEXT("none");

	FVcsMemoryLogger::Get().LogSession(LogEntry);

	return true;
}

bool FGitVcsProvider::PreviewRevert(const TArray<FString>& InFiles, FVcsRevertPreview& OutPreview) const
{
	OutPreview = FVcsRevertPreview();

	if (InFiles.Num() == 0)
	{
		OutPreview.ErrorMessage = TEXT("No files selected.");
		return false;
	}

	if (!bIsInitialized)
	{
		OutPreview.ErrorMessage = TEXT("Git repository is not initialized.");
		return false;
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	if (!RunGitCommand(TEXT("rev-parse --is-inside-work-tree"), StdOut, StdErr, ReturnCode, 10) || ReturnCode != 0)
	{
		OutPreview.ErrorMessage = FString::Printf(TEXT("Failed to verify Git working tree: %s"), *(StdErr.IsEmpty() ? StdOut : StdErr));
		return false;
	}

	TArray<FString> RelPaths;
	for (const FString& File : InFiles)
	{
		FString Rel = GetRelativePathToRepo(File);
		FPaths::NormalizeFilename(Rel);
		RelPaths.AddUnique(Rel);
	}

	FString PathspecFile;
	if (!GitVcsInternal::WritePathspecFile(RelPaths, PathspecFile, OutPreview.ErrorMessage))
	{
		return false;
	}

	auto CleanupPathspec = [&PathspecFile]()
	{
		IFileManager::Get().Delete(*PathspecFile, false, true);
	};

	// 1. Query tracked files in index (batched to avoid command-line length limits)
	TSet<FString> IndexTrackedSet;
	{
		const int32 BatchSize = 50;
		for (int32 i = 0; i < RelPaths.Num(); i += BatchSize)
		{
			TArray<FString> Chunk;
			for (int32 j = i; j < FMath::Min(i + BatchSize, RelPaths.Num()); ++j)
			{
				Chunk.Add(GitVcsInternal::QuotePath(RelPaths[j]));
			}
			TArray<uint8> LsBytes;
			FString LsErr;
			int32 LsRc = 0;
			FString Cmd = TEXT("ls-files -z -- ") + FString::Join(Chunk, TEXT(" "));
			if (!FVcsProcessHelper::RunProcessBinary(GitExecutablePath, Cmd, RepositoryRoot, LsBytes, LsErr, LsRc, 15) || LsRc != 0)
			{
				CleanupPathspec();
				OutPreview.ErrorMessage = FString::Printf(TEXT("Git ls-files failed during revert classification: %s"), *LsErr);
				return false;
			}
			for (FString& Token : GitVcsInternal::SplitNullDelimitedUtf8(LsBytes))
			{
				FPaths::NormalizeFilename(Token);
				IndexTrackedSet.Add(Token);
			}
		}
	}

	// 2. Query tracked files in HEAD (catches staged deletions not present in index)
	TSet<FString> HeadTrackedSet;
	{
		FString HeadOut, HeadErr;
		int32 HeadRc = 0;
		const bool bHasHead = RunGitCommand(TEXT("rev-parse --verify HEAD"), HeadOut, HeadErr, HeadRc, 10) && HeadRc == 0;
		if (bHasHead)
		{
			const int32 BatchSize = 50;
			for (int32 i = 0; i < RelPaths.Num(); i += BatchSize)
			{
				TArray<FString> Chunk;
				for (int32 j = i; j < FMath::Min(i + BatchSize, RelPaths.Num()); ++j)
				{
					Chunk.Add(GitVcsInternal::QuotePath(RelPaths[j]));
				}
				TArray<uint8> TreeBytes;
				FString TreeErr;
				int32 TreeRc = 0;
				FString TreeCmd = TEXT("ls-tree -r -z --name-only HEAD -- ") + FString::Join(Chunk, TEXT(" "));
				if (!FVcsProcessHelper::RunProcessBinary(GitExecutablePath, TreeCmd, RepositoryRoot, TreeBytes, TreeErr, TreeRc, 15) || TreeRc != 0)
				{
					CleanupPathspec();
					OutPreview.ErrorMessage = FString::Printf(TEXT("Git ls-tree failed during revert classification: %s"), *TreeErr);
					return false;
				}
				for (FString& Token : GitVcsInternal::SplitNullDelimitedUtf8(TreeBytes))
				{
					FPaths::NormalizeFilename(Token);
					HeadTrackedSet.Add(Token);
				}
			}
		}
	}

	// 3. Query git status -z to confirm untracked ('??') and rename sources
	TSet<FString> ExplicitUntrackedSet;
	TSet<FString> StatusTrackedSet;
	{
		const int32 BatchSize = 50;
		for (int32 i = 0; i < RelPaths.Num(); i += BatchSize)
		{
			TArray<FString> Chunk;
			for (int32 j = i; j < FMath::Min(i + BatchSize, RelPaths.Num()); ++j)
			{
				Chunk.Add(GitVcsInternal::QuotePath(RelPaths[j]));
			}
			TArray<uint8> StatusBytes;
			FString StatusErr;
			int32 StatusRc = 0;
			FString StatusCmd = TEXT("status --porcelain=v1 -z -uall -- ") + FString::Join(Chunk, TEXT(" "));
			if (!FVcsProcessHelper::RunProcessBinary(GitExecutablePath, StatusCmd, RepositoryRoot, StatusBytes, StatusErr, StatusRc, 15) || StatusRc != 0)
			{
				CleanupPathspec();
				OutPreview.ErrorMessage = FString::Printf(TEXT("Git status failed during revert classification: %s"), *StatusErr);
				return false;
			}

			TArray<FString> Tokens = GitVcsInternal::SplitNullDelimitedUtf8(StatusBytes);
			for (int32 k = 0; k < Tokens.Num(); ++k)
			{
				const FString& Entry = Tokens[k];
				if (Entry.Len() < 4)
				{
					continue;
				}
				const TCHAR X = Entry[0];
				const TCHAR Y = Entry[1];
				FString Path = Entry.RightChop(3);
				FPaths::NormalizeFilename(Path);

				if (X == '?' && Y == '?')
				{
					ExplicitUntrackedSet.Add(Path);
				}
				else if (X != '!' && Y != '!')
				{
					StatusTrackedSet.Add(Path);
					if ((X == 'R' || X == 'C' || Y == 'R' || Y == 'C') && (k + 1) < Tokens.Num())
					{
						FString OldPath = Tokens[++k];
						FPaths::NormalizeFilename(OldPath);
						StatusTrackedSet.Add(OldPath);
					}
				}
			}
		}
	}

	CleanupPathspec();

	for (const FString& RelPath : RelPaths)
	{
		if (IndexTrackedSet.Contains(RelPath) || HeadTrackedSet.Contains(RelPath) || StatusTrackedSet.Contains(RelPath))
		{
			OutPreview.TrackedFiles.Add(RelPath);
		}
		else if (ExplicitUntrackedSet.Contains(RelPath))
		{
			OutPreview.UntrackedFiles.Add(RelPath);
		}
		else
		{
			OutPreview.UnclassifiedFiles.Add(RelPath);
		}
	}

	if (OutPreview.UnclassifiedFiles.Num() > 0)
	{
		OutPreview.bClassificationSucceeded = false;
		OutPreview.ErrorMessage = FString::Printf(
			TEXT("Could not reliably classify %d path(s) (e.g. %s). Aborting to prevent unintended file loss."),
			OutPreview.UnclassifiedFiles.Num(),
			*OutPreview.UnclassifiedFiles[0]
		);
		return false;
	}

	OutPreview.bClassificationSucceeded = true;
	return true;
}

bool FGitVcsProvider::RevertTrackedFiles(const TArray<FString>& InTrackedFiles, FVcsRevertResult& OutResult)
{
	if (InTrackedFiles.Num() == 0)
	{
		OutResult.bSuccess = true;
		return true;
	}

	FVcsRevertPreview Preview;
	if (!PreviewRevert(InTrackedFiles, Preview))
	{
		OutResult.bSuccess = false;
		OutResult.SummaryError = Preview.ErrorMessage;
		return false;
	}

	if (Preview.UntrackedFiles.Num() > 0)
	{
		OutResult.bSuccess = false;
		OutResult.SummaryError = FString::Printf(TEXT("Refusing to revert untracked file(s) as tracked: %s"), *Preview.UntrackedFiles[0]);
		return false;
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	const bool bHasHead = RunGitCommand(TEXT("rev-parse --verify HEAD"), StdOut, StdErr, ReturnCode, 10) && ReturnCode == 0;

	// Query which files exist in HEAD so newly staged ('A ') files are unstaged without deleting them
	TSet<FString> InHeadSet;
	if (bHasHead)
	{
		const int32 BatchSize = 50;
		for (int32 i = 0; i < Preview.TrackedFiles.Num(); i += BatchSize)
		{
			TArray<FString> Chunk;
			for (int32 j = i; j < FMath::Min(i + BatchSize, Preview.TrackedFiles.Num()); ++j)
			{
				Chunk.Add(GitVcsInternal::QuotePath(Preview.TrackedFiles[j]));
			}
			TArray<uint8> TreeBytes;
			FString TreeErr;
			int32 TreeRc = 0;
			FString TreeCmd = TEXT("ls-tree -r -z --name-only HEAD -- ") + FString::Join(Chunk, TEXT(" "));
			if (!FVcsProcessHelper::RunProcessBinary(GitExecutablePath, TreeCmd, RepositoryRoot, TreeBytes, TreeErr, TreeRc, 15) || TreeRc != 0)
			{
				OutResult.bSuccess = false;
				OutResult.SummaryError = FString::Printf(TEXT("Failed to query HEAD tree during revert: %s"), *TreeErr);
				return false;
			}
			for (FString& Token : GitVcsInternal::SplitNullDelimitedUtf8(TreeBytes))
			{
				FPaths::NormalizeFilename(Token);
				InHeadSet.Add(Token);
			}
		}
	}

	bool bAllOk = true;
	for (const FString& RelPath : Preview.TrackedFiles)
	{
		const FString Quoted = GitVcsInternal::QuotePath(RelPath);
		OutResult.bStateMayBePartiallyModified = true;

		if (!bHasHead || !InHeadSet.Contains(RelPath))
		{
			// Newly added/staged file not in HEAD: unstage only, preserve working file
			StdOut.Empty();
			StdErr.Empty();
			if (RunGitCommand(TEXT("rm --cached --quiet -- ") + Quoted, StdOut, StdErr, ReturnCode, 15) && ReturnCode == 0)
			{
				OutResult.RevertedTrackedFiles.Add(RelPath);
			}
			else
			{
				bAllOk = false;
				OutResult.PerFileErrors.Add(RelPath, StdErr.IsEmpty() ? StdOut : StdErr);
			}
		}
		else
		{
			StdOut.Empty();
			StdErr.Empty();
			bool bRestored = RunGitCommand(TEXT("restore --staged --worktree --source=HEAD -- ") + Quoted, StdOut, StdErr, ReturnCode, 15);
			if (!bRestored || ReturnCode != 0)
			{
				// Fallback for older Git versions
				FString ResetOut, ResetErr;
				int32 ResetRc = 0;
				bool bResetOk = RunGitCommand(TEXT("reset -q HEAD -- ") + Quoted, ResetOut, ResetErr, ResetRc, 15) && ResetRc == 0;
				FString CheckoutOut, CheckoutErr;
				int32 CheckoutRc = 0;
				bool bCheckoutOk = RunGitCommand(TEXT("checkout HEAD -- ") + Quoted, CheckoutOut, CheckoutErr, CheckoutRc, 15) && CheckoutRc == 0;
				if (bResetOk && bCheckoutOk)
				{
					OutResult.RevertedTrackedFiles.Add(RelPath);
				}
				else
				{
					bAllOk = false;
					FString CombinedErr = StdErr.IsEmpty() ? (CheckoutErr.IsEmpty() ? ResetErr : CheckoutErr) : StdErr;
					OutResult.PerFileErrors.Add(RelPath, CombinedErr);
				}
			}
			else
			{
				OutResult.RevertedTrackedFiles.Add(RelPath);
			}
		}
	}

	OutResult.bSuccess = bAllOk && OutResult.PerFileErrors.Num() == 0;
	if (!OutResult.bSuccess)
	{
		TArray<FString> ErrorLines;
		for (const TPair<FString, FString>& Pair : OutResult.PerFileErrors)
		{
			ErrorLines.Add(FString::Printf(TEXT("%s: %s"), *Pair.Key, *Pair.Value));
		}
		OutResult.SummaryError = FString::Join(ErrorLines, TEXT("\n"));
	}
	return OutResult.bSuccess;
}

bool FGitVcsProvider::RemoveUntrackedFiles(const TArray<FString>& InUntrackedFiles, bool bCreateRecoveryBackup, FVcsRevertResult& OutResult)
{
	if (InUntrackedFiles.Num() == 0)
	{
		OutResult.bSuccess = true;
		return true;
	}

	FVcsRevertPreview Preview;
	if (!PreviewRevert(InUntrackedFiles, Preview))
	{
		OutResult.bSuccess = false;
		OutResult.SummaryError = Preview.ErrorMessage;
		return false;
	}

	if (Preview.TrackedFiles.Num() > 0)
	{
		OutResult.bSuccess = false;
		OutResult.SummaryError = FString::Printf(TEXT("Refusing to delete tracked file(s) via untracked removal: %s"), *Preview.TrackedFiles[0]);
		return false;
	}

	if (bCreateRecoveryBackup)
	{
		FString BackupRoot = !FPaths::ProjectSavedDir().IsEmpty()
			? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UEVCSPro"), TEXT("Backups"))
			: FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("UEVCSPro"), TEXT("Backups"));
		OutResult.BackupDirectory = FPaths::Combine(
			BackupRoot,
			FString::Printf(TEXT("Untracked_%s_%s"), *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")), *FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8))
		);
		IFileManager::Get().MakeDirectory(*OutResult.BackupDirectory, true);
	}

	bool bAllOk = true;
	for (const FString& RelPath : Preview.UntrackedFiles)
	{
		FString FullPath = FPaths::Combine(RepositoryRoot, RelPath);
		FPaths::NormalizeFilename(FullPath);
		if (!FPaths::FileExists(FullPath))
		{
			continue;
		}

		if (bCreateRecoveryBackup)
		{
			FString BackupPath = FPaths::Combine(OutResult.BackupDirectory, RelPath);
			FPaths::NormalizeFilename(BackupPath);
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(BackupPath), true);

			const int64 OriginalSize = IFileManager::Get().FileSize(*FullPath);
			const uint32 CopyResult = IFileManager::Get().Copy(*BackupPath, *FullPath);
			const int64 BackupSize = IFileManager::Get().FileSize(*BackupPath);
			if (CopyResult != COPY_OK || !FPaths::FileExists(BackupPath) || BackupSize != OriginalSize)
			{
				bAllOk = false;
				OutResult.PerFileErrors.Add(RelPath, TEXT("Failed to create verified recovery backup; file was NOT deleted."));
				continue;
			}
			OutResult.BackedUpUntrackedFiles.Add(BackupPath);
		}

		OutResult.bStateMayBePartiallyModified = true;
		if (IFileManager::Get().Delete(*FullPath, false, true))
		{
			OutResult.RemovedUntrackedFiles.Add(RelPath);
		}
		else
		{
			bAllOk = false;
			OutResult.PerFileErrors.Add(RelPath, TEXT("Failed to delete untracked file on disk."));
		}
	}

	OutResult.bSuccess = bAllOk && OutResult.PerFileErrors.Num() == 0;
	if (!OutResult.bSuccess)
	{
		TArray<FString> ErrorLines;
		for (const TPair<FString, FString>& Pair : OutResult.PerFileErrors)
		{
			ErrorLines.Add(FString::Printf(TEXT("%s: %s"), *Pair.Key, *Pair.Value));
		}
		OutResult.SummaryError = FString::Join(ErrorLines, TEXT("\n"));
	}
	return OutResult.bSuccess;
}

bool FGitVcsProvider::Revert(const TArray<FString>& InFiles, FString& OutError)
{
	if (InFiles.Num() == 0)
	{
		OutError = TEXT("No files selected to revert.");
		return false;
	}

	FVcsRevertPreview Preview;
	if (!PreviewRevert(InFiles, Preview))
	{
		OutError = Preview.ErrorMessage;
		return false;
	}

	FVcsRevertResult TrackedResult;
	if (Preview.TrackedFiles.Num() > 0 && !RevertTrackedFiles(Preview.TrackedFiles, TrackedResult))
	{
		OutError = TrackedResult.SummaryError;
		return false;
	}

	if (Preview.UntrackedFiles.Num() > 0)
	{
		OutError = FString::Printf(
			TEXT("Skipped %d untracked file(s) (use Remove Untracked Files to delete with backup): %s"),
			Preview.UntrackedFiles.Num(),
			*FString::Join(Preview.UntrackedFiles, TEXT(", "))
		);
		return false;
	}

	// Auto-log to memory.md
	FVcsStatus Status = GetStatus();
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Git");
	LogEntry.BranchOrChangelist = Status.CurrentBranch;
	LogEntry.Action = TEXT("Revert");
	for (const FString& File : TrackedResult.RevertedTrackedFiles)
	{
		LogEntry.Files.Add(FPaths::GetCleanFilename(File));
	}
	LogEntry.Description = TEXT("Reverted local tracked changes");
	LogEntry.Result = TEXT("Success");
	LogEntry.Conflicts = TEXT("none");

	FVcsMemoryLogger::Get().LogSession(LogEntry);

	return true;
}

TArray<FVcsHistoryEntry> FGitVcsProvider::GetHistory(const FString& InFilePath, int32 MaxCount)
{
	TArray<FVcsHistoryEntry> Result;
	FString StdOut, StdErr;
	int32 ReturnCode = 0;

	FString FileArg;
	if (!InFilePath.IsEmpty())
	{
		FString RelPath = GetRelativePathToRepo(InFilePath);
		FileArg = FString::Printf(TEXT("-- \"%s\""), *RelPath);
	}

	FString Command = FString::Printf(TEXT("log -n %d --pretty=format:\"%%H|%%h|%%an|%%ad|%%s\" --date=iso %s"), MaxCount, *FileArg);
	if (!RunGitCommand(Command, StdOut, StdErr, ReturnCode, 15) || ReturnCode != 0)
	{
		return Result;
	}

	TArray<FString> Lines;
	StdOut.ParseIntoArrayLines(Lines, true);

	for (const FString& Line : Lines)
	{
		TArray<FString> Parts;
		Line.ParseIntoArray(Parts, TEXT("|"));
		if (Parts.Num() >= 5)
		{
			FVcsHistoryEntry Entry;
			Entry.RevisionId = Parts[0];
			Entry.ShortRevisionId = Parts[1];
			Entry.Author = Parts[2];
			FDateTime::ParseIso8601(*Parts[3], Entry.Date);
			Entry.Message = Parts[4];
			Result.Add(Entry);
		}
	}

	return Result;
}

bool FGitVcsProvider::Sync(FString& OutMessage)
{
	FString StdOut, StdErr;
	int32 ReturnCode = 0;

	// Use --autostash so any uncommitted changes are safely preserved and reapplied
	bool bSuccess = RunGitCommand(TEXT("pull --rebase --autostash"), StdOut, StdErr, ReturnCode, 60);
	if (!bSuccess || ReturnCode != 0)
	{
		// Fallback to standard pull
		StdOut.Empty();
		StdErr.Empty();
		bSuccess = RunGitCommand(TEXT("pull"), StdOut, StdErr, ReturnCode, 60);
	}

	OutMessage = StdOut + (StdErr.IsEmpty() ? TEXT("") : TEXT("\n") + StdErr);

	// Log sync event to memory.md
	FVcsStatus Status = GetStatus();
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Git");
	LogEntry.BranchOrChangelist = Status.CurrentBranch;
	LogEntry.Action = TEXT("Sync");
	LogEntry.Description = TEXT("Git pull rebase autostash");
	LogEntry.Result = bSuccess ? TEXT("Success") : TEXT("Failed");
	LogEntry.Notes = OutMessage.Left(200);

	FVcsMemoryLogger::Get().LogSession(LogEntry);

	return bSuccess && ReturnCode == 0;
}

bool FGitVcsProvider::Push(FString& OutMessage)
{
	FString StdOut, StdErr;
	int32 ReturnCode = 0;

	// Push current branch to upstream remote
	bool bSuccess = RunGitCommand(TEXT("push"), StdOut, StdErr, ReturnCode, 120);
	if (!bSuccess || ReturnCode != 0)
	{
		// Fallback: If no upstream branch is set yet, try pushing with -u origin HEAD
		if (StdErr.Contains(TEXT("--set-upstream")) || StdErr.Contains(TEXT("no upstream branch")))
		{
			StdOut.Empty();
			StdErr.Empty();
			bSuccess = RunGitCommand(TEXT("push -u origin HEAD"), StdOut, StdErr, ReturnCode, 120);
		}
	}

	OutMessage = StdOut + (StdErr.IsEmpty() ? TEXT("") : TEXT("\n") + StdErr);

	// Log push event to memory.md
	FVcsStatus Status = GetStatus();
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Git");
	LogEntry.BranchOrChangelist = Status.CurrentBranch;
	LogEntry.Action = TEXT("Push");
	LogEntry.Description = TEXT("Git push");
	LogEntry.Result = bSuccess ? TEXT("Success") : TEXT("Failed");
	LogEntry.Notes = OutMessage.Left(200);

	FVcsMemoryLogger::Get().LogSession(LogEntry);

	return bSuccess && ReturnCode == 0;
}

bool FGitVcsProvider::Lock(const TArray<FString>& InFiles, FString& OutError)
{
	// Git LFS lock support
	for (const FString& File : InFiles)
	{
		FString RelPath = GetRelativePathToRepo(File);
		FString StdOut, StdErr;
		int32 ReturnCode = 0;
		if (!RunGitCommand(FString::Printf(TEXT("lfs lock \"%s\""), *RelPath), StdOut, StdErr, ReturnCode, 15) || ReturnCode != 0)
		{
			OutError = StdErr;
			return false;
		}
	}
	return true;
}

bool FGitVcsProvider::Unlock(const TArray<FString>& InFiles, FString& OutError)
{
	// Git LFS unlock support
	for (const FString& File : InFiles)
	{
		FString RelPath = GetRelativePathToRepo(File);
		FString StdOut, StdErr;
		int32 ReturnCode = 0;
		if (!RunGitCommand(FString::Printf(TEXT("lfs unlock \"%s\""), *RelPath), StdOut, StdErr, ReturnCode, 15) || ReturnCode != 0)
		{
			OutError = StdErr;
			return false;
		}
	}
	return true;
}

bool FGitVcsProvider::Shelve(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError)
{
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	FString SafeDescription = InDescription.IsEmpty() ? TEXT("UE-VCS-Pro Shelve") : InDescription;

	FString Command;
	if (InFiles.Num() > 0)
	{
		TArray<FString> QuotedFiles;
		for (const FString& File : InFiles)
		{
			FString RelPath = GetRelativePathToRepo(File);
			QuotedFiles.Add(FString::Printf(TEXT("\"%s\""), *RelPath));
		}
		Command = FString::Printf(TEXT("stash push -m \"%s\" -- %s"), *SafeDescription, *FString::Join(QuotedFiles, TEXT(" ")));
	}
	else
	{
		Command = FString::Printf(TEXT("stash push -u -m \"%s\""), *SafeDescription);
	}

	bool bSuccess = RunGitCommand(Command, StdOut, StdErr, ReturnCode, 30);
	if (!bSuccess || ReturnCode != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	// Auto-log to memory.md
	FVcsStatus Status = GetStatus();
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Git");
	LogEntry.BranchOrChangelist = Status.CurrentBranch;
	LogEntry.Action = TEXT("Shelve");
	for (const FString& File : InFiles)
	{
		LogEntry.Files.Add(FPaths::GetCleanFilename(File));
	}
	LogEntry.Description = SafeDescription;
	LogEntry.Result = TEXT("Success (Stashed)");
	LogEntry.Conflicts = TEXT("none");

	FVcsMemoryLogger::Get().LogSession(LogEntry);
	return true;
}

bool FGitVcsProvider::Unshelve(const FString& InShelveIdOrName, FString& OutError)
{
	FString StdOut, StdErr;
	int32 ReturnCode = 0;

	FString Command = InShelveIdOrName.IsEmpty() ? TEXT("stash pop") : FString::Printf(TEXT("stash pop %s"), *InShelveIdOrName);
	bool bSuccess = RunGitCommand(Command, StdOut, StdErr, ReturnCode, 30);
	if (!bSuccess || ReturnCode != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	// Auto-log to memory.md
	FVcsStatus Status = GetStatus();
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Git");
	LogEntry.BranchOrChangelist = Status.CurrentBranch;
	LogEntry.Action = TEXT("Unshelve");
	LogEntry.Description = InShelveIdOrName.IsEmpty() ? TEXT("Popped top stash") : InShelveIdOrName;
	LogEntry.Result = TEXT("Success");
	LogEntry.Conflicts = TEXT("none");

	FVcsMemoryLogger::Get().LogSession(LogEntry);
	return true;
}

bool FGitVcsProvider::DumpRevisionToFile(const FString& InFilePath, const FString& InRevision, const FString& OutTempFilePath, FString& OutError)
{
	if (!bIsInitialized && !Initialize())
	{
		OutError = TEXT("Git repository is not initialized.");
		return false;
	}

	if (OutTempFilePath.IsEmpty())
	{
		OutError = TEXT("Destination temporary file path cannot be empty.");
		return false;
	}

	FString RelPath = GetRelativePathToRepo(InFilePath);
	FPaths::NormalizeFilename(RelPath);
	FString RevisionSpec = InRevision.IsEmpty() ? TEXT("HEAD") : InRevision;

	// Never write directly to the working copy inside DumpRevisionToFile; always write to a unique temp first
	const FString RawExportPath = FVcsProcessHelper::CreateUniqueTempFilePath(TEXT("GitRevExport"), TEXT(".tmp"));
	auto CleanupRaw = [&RawExportPath]()
	{
		IFileManager::Get().Delete(*RawExportPath, false, true);
	};

	FString Arguments = FString::Printf(TEXT("show %s:%s"), *RevisionSpec, *GitVcsInternal::QuotePath(RelPath));
	int32 ReturnCode = 0;
	bool bTimedOut = false;
	bool bCancelled = false;
	if (!FVcsProcessHelper::RunProcessToFile(GitExecutablePath, Arguments, RepositoryRoot, RawExportPath, OutError, ReturnCode, 60, nullptr, nullptr, &bTimedOut, &bCancelled) || ReturnCode != 0)
	{
		CleanupRaw();
		if (OutError.IsEmpty())
		{
			OutError = FString::Printf(TEXT("git show %s:%s failed (exit code %d)."), *RevisionSpec, *RelPath, ReturnCode);
		}
		return false;
	}

	// Check if exported blob is a Git LFS pointer and materialize it via git lfs smudge
	const int64 RawSize = IFileManager::Get().FileSize(*RawExportPath);
	if (RawSize > 0 && RawSize <= 1024)
	{
		TArray<uint8> RawBytes;
		if (FFileHelper::LoadFileToArray(RawBytes, *RawExportPath) && GitVcsInternal::IsGitLfsPointerBytes(RawBytes))
		{
			const FString SmudgedPath = FVcsProcessHelper::CreateUniqueTempFilePath(TEXT("GitLfsSmudge"), TEXT(".tmp"));
			FString SmudgeErr;
			int32 SmudgeRc = 0;
			const bool bSmudgeOk = FVcsProcessHelper::RunProcessToFile(
				GitExecutablePath,
				TEXT("lfs smudge"),
				RepositoryRoot,
				SmudgedPath,
				SmudgeErr,
				SmudgeRc,
				120,
				nullptr,
				nullptr,
				&bTimedOut,
				&bCancelled,
				RawExportPath
			);

			CleanupRaw();

			if (!bSmudgeOk || SmudgeRc != 0 || !FPaths::FileExists(SmudgedPath) || IFileManager::Get().FileSize(*SmudgedPath) <= 0)
			{
				IFileManager::Get().Delete(*SmudgedPath, false, true);
				OutError = FString::Printf(
					TEXT("Revision %s of %s is a Git LFS pointer and could not be materialized: %s"),
					*RevisionSpec,
					*RelPath,
					*(SmudgeErr.IsEmpty() ? TEXT("git lfs smudge failed or object is unavailable") : SmudgeErr)
				);
				return false;
			}

			// Verify smudge didn't just emit another pointer
			const int64 SmudgedSize = IFileManager::Get().FileSize(*SmudgedPath);
			if (SmudgedSize <= 1024)
			{
				TArray<uint8> SmudgedBytes;
				if (FFileHelper::LoadFileToArray(SmudgedBytes, *SmudgedPath) && GitVcsInternal::IsGitLfsPointerBytes(SmudgedBytes))
				{
					IFileManager::Get().Delete(*SmudgedPath, false, true);
					OutError = FString::Printf(TEXT("Git LFS smudge returned an unmaterialized pointer for %s at %s."), *RelPath, *RevisionSpec);
					return false;
				}
			}

			if (!IFileManager::Get().Move(*OutTempFilePath, *SmudgedPath, true, true))
			{
				IFileManager::Get().Delete(*SmudgedPath, false, true);
				OutError = FString::Printf(TEXT("Failed to move materialized LFS revision to %s."), *OutTempFilePath);
				return false;
			}

			return FPaths::FileExists(OutTempFilePath);
		}
	}

	if (!IFileManager::Get().Move(*OutTempFilePath, *RawExportPath, true, true))
	{
		CleanupRaw();
		OutError = FString::Printf(TEXT("Failed to move exported revision to %s."), *OutTempFilePath);
		return false;
	}

	return FPaths::FileExists(OutTempFilePath);
}

TArray<FString> FGitVcsProvider::GetBranches(FString& OutCurrentBranch)
{
	TArray<FString> Branches;
	OutCurrentBranch = TEXT("main");

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	if (RunGitCommand(TEXT("branch -a --no-color"), StdOut, StdErr, ReturnCode, 10) && ReturnCode == 0)
	{
		TArray<FString> Lines;
		StdOut.ParseIntoArrayLines(Lines, true);
		for (FString Line : Lines)
		{
			Line.TrimStartAndEndInline();
			if (Line.IsEmpty()) continue;

			bool bIsCurrent = false;
			if (Line.StartsWith(TEXT("* ")))
			{
				bIsCurrent = true;
				Line = Line.RightChop(2).TrimStartAndEnd();
				OutCurrentBranch = Line;
			}

			if (Line.Contains(TEXT("->")))
			{
				continue; // Skip remotes/origin/HEAD -> origin/main
			}

			if (Line.StartsWith(TEXT("remotes/")))
			{
				Line = Line.RightChop(8).TrimStartAndEnd();
			}

			if (!Branches.Contains(Line))
			{
				Branches.Add(Line);
			}
		}
	}

	if (Branches.Num() == 0)
	{
		Branches.Add(OutCurrentBranch);
	}

	return Branches;
}

bool FGitVcsProvider::SwitchBranch(const FString& InBranchName, FString& OutError)
{
	if (InBranchName.IsEmpty())
	{
		OutError = TEXT("Branch name cannot be empty.");
		return false;
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;

	// Checkout / switch branch
	FString CleanBranch = InBranchName;
	if (CleanBranch.StartsWith(TEXT("origin/")))
	{
		CleanBranch = CleanBranch.RightChop(7);
	}

	bool bSuccess = RunGitCommand(FString::Printf(TEXT("checkout \"%s\""), *CleanBranch), StdOut, StdErr, ReturnCode, 30);
	if (!bSuccess || ReturnCode != 0)
	{
		// Fallback to git switch
		StdOut.Empty();
		StdErr.Empty();
		bSuccess = RunGitCommand(FString::Printf(TEXT("switch \"%s\""), *CleanBranch), StdOut, StdErr, ReturnCode, 30);
	}

	if (!bSuccess || ReturnCode != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	// Auto-log to memory.md
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Git");
	LogEntry.BranchOrChangelist = CleanBranch;
	LogEntry.Action = TEXT("Switch Branch");
	LogEntry.Description = FString::Printf(TEXT("Switched active branch to %s"), *CleanBranch);
	LogEntry.Result = TEXT("Success");
	FVcsMemoryLogger::Get().LogSession(LogEntry);

	return true;
}

bool FGitVcsProvider::CreateBranch(const FString& InNewBranchName, const FString& InStartPoint, FString& OutError)
{
	if (InNewBranchName.TrimStartAndEnd().IsEmpty())
	{
		OutError = TEXT("New branch name cannot be empty.");
		return false;
	}

	FString CleanName = InNewBranchName.TrimStartAndEnd();
	FString StartPoint = InStartPoint.TrimStartAndEnd();
	FString Command = StartPoint.IsEmpty()
		? FString::Printf(TEXT("checkout -b \"%s\""), *CleanName)
		: FString::Printf(TEXT("checkout -b \"%s\" \"%s\""), *CleanName, *StartPoint);

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bSuccess = RunGitCommand(Command, StdOut, StdErr, ReturnCode, 30);
	if (!bSuccess || ReturnCode != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}

	// Auto-log to memory.md
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Git");
	LogEntry.BranchOrChangelist = CleanName;
	LogEntry.Action = TEXT("Create Branch");
	LogEntry.Description = FString::Printf(TEXT("Created and checked out new branch %s"), *CleanName);
	LogEntry.Result = TEXT("Success");
	FVcsMemoryLogger::Get().LogSession(LogEntry);

	return true;
}

bool FGitVcsProvider::DeleteBranch(const FString& InBranchName, bool bForce, FString& OutError)
{
	if (InBranchName.TrimStartAndEnd().IsEmpty())
	{
		OutError = TEXT("Branch name cannot be empty.");
		return false;
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	FString Flag = bForce ? TEXT("-D") : TEXT("-d");
	bool bSuccess = RunGitCommand(FString::Printf(TEXT("branch %s \"%s\""), *Flag, *InBranchName.TrimStartAndEnd()), StdOut, StdErr, ReturnCode, 15);
	if (!bSuccess || ReturnCode != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}
	return true;
}

TArray<FVcsShelveEntry> FGitVcsProvider::GetShelvedChanges()
{
	TArray<FVcsShelveEntry> Shelves;
	FString StdOut, StdErr;
	int32 ReturnCode = 0;

	if (!RunGitCommand(TEXT("stash list --pretty=format:\"%gd|%h|%ad|%s\" --date=iso"), StdOut, StdErr, ReturnCode, 15) || ReturnCode != 0)
	{
		return Shelves;
	}

	TArray<FString> Lines;
	StdOut.ParseIntoArrayLines(Lines, true);

	for (const FString& Line : Lines)
	{
		TArray<FString> Parts;
		Line.ParseIntoArray(Parts, TEXT("|"));
		if (Parts.Num() >= 4)
		{
			FVcsShelveEntry Entry;
			Entry.Id = Parts[0].TrimStartAndEnd(); // e.g. stash@{0}
			Entry.Name = Parts[1].TrimStartAndEnd();
			FDateTime::ParseIso8601(*Parts[2], Entry.Date);
			Entry.Description = Parts[3].TrimStartAndEnd();

			// Extract originating branch from "WIP on <branch>: ..." or "On <branch>: ..."
			int32 ColonIdx = Entry.Description.Find(TEXT(":"));
			if (ColonIdx != INDEX_NONE)
			{
				FString Prefix = Entry.Description.Left(ColonIdx).TrimStartAndEnd();
				if (Prefix.StartsWith(TEXT("WIP on ")))
				{
					Entry.BranchName = Prefix.RightChop(7).TrimStartAndEnd();
				}
				else if (Prefix.StartsWith(TEXT("On ")))
				{
					Entry.BranchName = Prefix.RightChop(3).TrimStartAndEnd();
				}
			}
			// Files are loaded lazily via GetShelveFiles when a stash is selected/expanded
			Shelves.Add(Entry);
		}
	}

	return Shelves;
}

TArray<FString> FGitVcsProvider::GetShelveFiles(const FString& InShelveId)
{
	TArray<FString> Files;
	if (InShelveId.IsEmpty())
	{
		return Files;
	}

	FString StashFilesOut, StashFilesErr;
	int32 StashFilesRet = 0;
	if (RunGitCommand(FString::Printf(TEXT("stash show --name-only \"%s\""), *InShelveId), StashFilesOut, StashFilesErr, StashFilesRet, 10) && StashFilesRet == 0)
	{
		StashFilesOut.ParseIntoArrayLines(Files, true);
	}
	return Files;
}

bool FGitVcsProvider::DropShelve(const FString& InShelveId, FString& OutError)
{
	if (InShelveId.IsEmpty())
	{
		OutError = TEXT("Stash ID cannot be empty.");
		return false;
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bSuccess = RunGitCommand(FString::Printf(TEXT("stash drop \"%s\""), *InShelveId), StdOut, StdErr, ReturnCode, 15);
	if (!bSuccess || ReturnCode != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}
	return true;
}

bool FGitVcsProvider::ApplyShelve(const FString& InShelveId, FString& OutError)
{
	if (InShelveId.IsEmpty())
	{
		OutError = TEXT("Stash ID cannot be empty.");
		return false;
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	bool bSuccess = RunGitCommand(FString::Printf(TEXT("stash apply \"%s\""), *InShelveId), StdOut, StdErr, ReturnCode, 30);
	if (!bSuccess || ReturnCode != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}
	return true;
}

TMap<FString, FString> FGitVcsProvider::GetLockedFiles()
{
	TMap<FString, FString> Locks;
	FString StdOut, StdErr;
	int32 ReturnCode = 0;

	// Query Git LFS locks
	if (RunGitCommand(TEXT("lfs locks"), StdOut, StdErr, ReturnCode, 10) && ReturnCode == 0)
	{
		TArray<FString> Lines;
		StdOut.ParseIntoArrayLines(Lines, true);
		for (const FString& Line : Lines)
		{
			// Format: <path> <user> ID:<id>
			// e.g. Content/Characters/Hero.uasset JohnDoe ID:123
			TArray<FString> Tokens;
			Line.ParseIntoArrayWS(Tokens);
			if (Tokens.Num() >= 2)
			{
				FString Path = Tokens[0];
				FString Owner = Tokens[1];
				FPaths::NormalizeFilename(Path);
				Locks.Add(Path, Owner);
			}
		}
	}

	return Locks;
}

TArray<FString> FGitVcsProvider::GetFilesInRevision(const FString& InRevisionId)
{
	TArray<FString> Files;
	if (InRevisionId.IsEmpty()) return Files;

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	if (RunGitCommand(FString::Printf(TEXT("show --name-only --pretty=\"\" %s"), *InRevisionId), StdOut, StdErr, ReturnCode, 15) && ReturnCode == 0)
	{
		StdOut.ParseIntoArrayLines(Files, true);
	}
	return Files;
}

FVcsProviderCapabilities FGitVcsProvider::GetCapabilities() const
{
	FVcsProviderCapabilities Caps;
	Caps.bSupportsBranches = bIsInitialized;
	Caps.bSupportsBranchManagement = bIsInitialized;
	Caps.bSupportsShelving = bIsInitialized;
	Caps.bSupportsShelfBrowsing = bIsInitialized;
	Caps.bSupportsLocking = bIsInitialized;
	Caps.bSupportsRevisionDump = bIsInitialized;
	Caps.bSupportsPush = bIsInitialized;
	Caps.bSupportsSafeSync = bIsInitialized;
	Caps.bSupportsNamedChangelists = false;
	Caps.bSupportsWorldPartitionReview = true;
	Caps.bSupportsRepoHistory = bIsInitialized;
	Caps.bSupportsTags = bIsInitialized;
	return Caps;
}

bool FGitVcsProvider::PreviewSync(FVcsSyncPreview& OutPreview)
{
	OutPreview = FVcsSyncPreview();
	if (!bIsInitialized && !Initialize())
	{
		OutPreview.ErrorMessage = TEXT("Git repository is not initialized.");
		return false;
	}

	// 1. Detect in-progress merge or rebase
	const FString GitDir = FPaths::Combine(RepositoryRoot, TEXT(".git"));
	if (FPaths::FileExists(FPaths::Combine(GitDir, TEXT("MERGE_HEAD"))))
	{
		OutPreview.bSyncInProgress = true;
		OutPreview.ActiveSyncState = TEXT("Merge in progress");
	}
	else if (FPaths::DirectoryExists(FPaths::Combine(GitDir, TEXT("rebase-merge"))) ||
		FPaths::DirectoryExists(FPaths::Combine(GitDir, TEXT("rebase-apply"))))
	{
		OutPreview.bSyncInProgress = true;
		OutPreview.ActiveSyncState = TEXT("Rebase in progress");
	}

	// 2. Fetch remote refs without mutating working tree
	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	if (!RunGitCommand(TEXT("fetch --quiet"), StdOut, StdErr, ReturnCode, 30) || ReturnCode != 0)
	{
		OutPreview.ErrorMessage = FString::Printf(TEXT("Git fetch failed: %s"), *(StdErr.IsEmpty() ? StdOut : StdErr));
		return false;
	}

	// 3. Query incoming commits and files against upstream
	StdOut.Empty();
	StdErr.Empty();
	if (RunGitCommand(TEXT("log --oneline HEAD..@{u}"), StdOut, StdErr, ReturnCode, 15) && ReturnCode == 0)
	{
		StdOut.ParseIntoArrayLines(OutPreview.IncomingCommits, true);
	}

	StdOut.Empty();
	StdErr.Empty();
	if (RunGitCommand(TEXT("diff --name-only HEAD..@{u}"), StdOut, StdErr, ReturnCode, 15) && ReturnCode == 0)
	{
		StdOut.ParseIntoArrayLines(OutPreview.IncomingFiles, true);
	}

	OutPreview.bHasIncomingChanges = (OutPreview.IncomingCommits.Num() > 0 || OutPreview.IncomingFiles.Num() > 0);
	OutPreview.bSuccess = true;
	return true;
}

bool FGitVcsProvider::SafeSync(EVcsSyncPolicy Policy, FVcsSyncResult& OutResult)
{
	OutResult = FVcsSyncResult();
	if (!bIsInitialized && !Initialize())
	{
		OutResult.Message = TEXT("Git repository is not initialized.");
		return false;
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	const FString Command = (Policy == EVcsSyncPolicy::Rebase)
		? TEXT("pull --rebase --autostash")
		: TEXT("pull --no-rebase");

	const bool bOk = RunGitCommand(Command, StdOut, StdErr, ReturnCode, 60);
	OutResult.Message = (StdOut + (StdErr.IsEmpty() ? TEXT("") : TEXT("\n") + StdErr)).TrimStartAndEnd();

	// Check for unmerged/conflicted files
	FString ConflictOut, ConflictErr;
	int32 ConflictRc = 0;
	if (RunGitCommand(TEXT("diff --name-only --diff-filter=U"), ConflictOut, ConflictErr, ConflictRc, 10) && ConflictRc == 0)
	{
		ConflictOut.ParseIntoArrayLines(OutResult.ConflictedFiles, true);
		OutResult.bHasConflicts = (OutResult.ConflictedFiles.Num() > 0);
	}

	OutResult.bSuccess = bOk && ReturnCode == 0 && !OutResult.bHasConflicts;

	FVcsStatus Status = GetStatus();
	FVcsSessionLogEntry LogEntry;
	LogEntry.Timestamp = FDateTime::Now();
	LogEntry.BackendName = TEXT("Git");
	LogEntry.BranchOrChangelist = Status.CurrentBranch;
	LogEntry.Action = TEXT("Sync");
	LogEntry.Description = (Policy == EVcsSyncPolicy::Rebase) ? TEXT("Git safe sync (rebase)") : TEXT("Git safe sync (merge)");
	LogEntry.Result = OutResult.bSuccess ? TEXT("Success") : (OutResult.bHasConflicts ? TEXT("Conflicts") : TEXT("Failed"));
	LogEntry.Conflicts = OutResult.bHasConflicts ? FString::Join(OutResult.ConflictedFiles, TEXT(", ")) : TEXT("none");
	FVcsMemoryLogger::Get().LogSession(LogEntry);

	return OutResult.bSuccess;
}

bool FGitVcsProvider::ContinueSync(FVcsSyncResult& OutResult)
{
	OutResult = FVcsSyncResult();
	if (!bIsInitialized && !Initialize())
	{
		OutResult.Message = TEXT("Git repository is not initialized.");
		return false;
	}

	const FString GitDir = FPaths::Combine(RepositoryRoot, TEXT(".git"));
	FString Command;
	if (FPaths::FileExists(FPaths::Combine(GitDir, TEXT("MERGE_HEAD"))))
	{
		Command = TEXT("commit --no-edit");
	}
	else if (FPaths::DirectoryExists(FPaths::Combine(GitDir, TEXT("rebase-merge"))) ||
		FPaths::DirectoryExists(FPaths::Combine(GitDir, TEXT("rebase-apply"))))
	{
		Command = TEXT("-c core.editor=true rebase --continue");
	}
	else
	{
		OutResult.Message = TEXT("No merge or rebase is currently in progress.");
		return false;
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	const bool bOk = RunGitCommand(Command, StdOut, StdErr, ReturnCode, 60);
	OutResult.Message = (StdOut + (StdErr.IsEmpty() ? TEXT("") : TEXT("\n") + StdErr)).TrimStartAndEnd();
	OutResult.bSuccess = bOk && ReturnCode == 0;
	return OutResult.bSuccess;
}

bool FGitVcsProvider::AbortSync(FString& OutError)
{
	if (!bIsInitialized && !Initialize())
	{
		OutError = TEXT("Git repository is not initialized.");
		return false;
	}

	const FString GitDir = FPaths::Combine(RepositoryRoot, TEXT(".git"));
	FString Command;
	if (FPaths::FileExists(FPaths::Combine(GitDir, TEXT("MERGE_HEAD"))))
	{
		Command = TEXT("merge --abort");
	}
	else if (FPaths::DirectoryExists(FPaths::Combine(GitDir, TEXT("rebase-merge"))) ||
		FPaths::DirectoryExists(FPaths::Combine(GitDir, TEXT("rebase-apply"))))
	{
		Command = TEXT("rebase --abort");
	}
	else
	{
		OutError = TEXT("No merge or rebase is currently in progress.");
		return false;
	}

	FString StdOut, StdErr;
	int32 ReturnCode = 0;
	const bool bOk = RunGitCommand(Command, StdOut, StdErr, ReturnCode, 30);
	if (!bOk || ReturnCode != 0)
	{
		OutError = StdErr.IsEmpty() ? StdOut : StdErr;
		return false;
	}
	return true;
}


namespace GitHistoryInternal
{
	static FString SanitizeRefName(const FString& InRef)
	{
		FString Clean = InRef.TrimStartAndEnd();
		if (Clean.IsEmpty() || Clean.StartsWith(TEXT("-")))
		{
			return FString();
		}
		Clean.ReplaceInline(TEXT("\""), TEXT(""));
		Clean.ReplaceInline(TEXT("\r"), TEXT(""));
		Clean.ReplaceInline(TEXT("\n"), TEXT(""));
		return Clean;
	}

	static bool ParseCommitRecord(const FString& Record, FVcsCommitDetails& OutCommit)
	{
		TArray<FString> Fields;
		Record.ParseIntoArray(Fields, TEXT("\x1f"), false);
		if (Fields.Num() < 8)
		{
			return false;
		}

		OutCommit.bSuccess = true;
		OutCommit.RevisionId = Fields[0].TrimStartAndEnd();
		OutCommit.ShortRevisionId = Fields[1].TrimStartAndEnd();
		OutCommit.Author = Fields[2].TrimStartAndEnd();
		OutCommit.AuthorEmail = Fields[3].TrimStartAndEnd();
		FDateTime::ParseIso8601(*Fields[4].TrimStartAndEnd(), OutCommit.Date);

		FString ParentsStr = Fields[5].TrimStartAndEnd();
		if (!ParentsStr.IsEmpty())
		{
			ParentsStr.ParseIntoArrayWS(OutCommit.ParentIds);
		}

		FString RefsStr = Fields[6].TrimStartAndEnd();
		if (!RefsStr.IsEmpty())
		{
			TArray<FString> RawRefs;
			RefsStr.ParseIntoArray(RawRefs, TEXT(","), true);
			for (FString& R : RawRefs)
			{
				R.TrimStartAndEndInline();
				if (!R.IsEmpty())
				{
					OutCommit.RefLabels.Add(R);
				}
			}
		}

		OutCommit.Subject = Fields[7].TrimStartAndEnd();
		OutCommit.FullMessage = (Fields.Num() >= 9) ? Fields[8].TrimEnd() : OutCommit.Subject;
		return !OutCommit.RevisionId.IsEmpty();
	}

	static bool MatchesSearch(const FVcsCommitDetails& Commit, const FString& QueryLower)
	{
		if (QueryLower.IsEmpty())
		{
			return true;
		}
		return Commit.RevisionId.ToLower().Contains(QueryLower)
			|| Commit.ShortRevisionId.ToLower().Contains(QueryLower)
			|| Commit.Author.ToLower().Contains(QueryLower)
			|| Commit.AuthorEmail.ToLower().Contains(QueryLower)
			|| Commit.Subject.ToLower().Contains(QueryLower)
			|| Commit.FullMessage.ToLower().Contains(QueryLower);
	}
}

FVcsRepoHistoryPage FGitVcsProvider::GetRepositoryHistory(const FVcsRepoHistoryQuery& Query)
{
	FVcsRepoHistoryPage Page;
	if (!bIsInitialized && !Initialize())
	{
		Page.ErrorMessage = TEXT("Git repository is not initialized.");
		return Page;
	}

	// Check if repository has any commits at all
	{
		FString HeadOut, HeadErr;
		int32 HeadRc = 0;
		const bool bHasHead = RunGitCommand(TEXT("rev-parse --verify HEAD"), HeadOut, HeadErr, HeadRc, 10) && HeadRc == 0;
		if (!bHasHead)
		{
			FString RefsOut, RefsErr;
			int32 RefsRc = 0;
			RunGitCommand(TEXT("show-ref"), RefsOut, RefsErr, RefsRc, 10);
			if (RefsOut.TrimStartAndEnd().IsEmpty())
			{
				Page.bSuccess = true;
				Page.bIsEmptyRepo = true;
				Page.bHasMore = false;
				return Page;
			}
		}
	}

	FString TargetRef = Query.RefName.TrimStartAndEnd().IsEmpty()
		? TEXT("HEAD")
		: GitHistoryInternal::SanitizeRefName(Query.RefName);
	if (TargetRef.IsEmpty())
	{
		Page.ErrorMessage = TEXT("Invalid branch or tag reference.");
		return Page;
	}

	// Verify ref resolves to a commit without touching working copy
	{
		FString VerifyOut, VerifyErr;
		int32 VerifyRc = 0;
		if (!RunGitCommand(FString::Printf(TEXT("rev-parse --verify \"%s^{commit}\""), *TargetRef), VerifyOut, VerifyErr, VerifyRc, 10) || VerifyRc != 0)
		{
			Page.ErrorMessage = FString::Printf(TEXT("Reference '%s' not found: %s"), *TargetRef, *(VerifyErr.IsEmpty() ? VerifyOut : VerifyErr));
			return Page;
		}
	}

	const int32 PageSize = FMath::Max(1, Query.MaxCount);
	const int32 Skip = FMath::Max(0, Query.Skip);
	const FString SearchLower = Query.SearchQuery.TrimStartAndEnd().ToLower();

	if (SearchLower.IsEmpty())
	{
		FString StdOut, StdErr;
		int32 Rc = 0;
		const FString Cmd = FString::Printf(
			TEXT("log \"%s\" --skip=%d -n %d --date=iso-strict --pretty=format:\"%%x1e%%H%%x1f%%h%%x1f%%an%%x1f%%ae%%x1f%%aI%%x1f%%P%%x1f%%D%%x1f%%s%%x1f%%B\""),
			*TargetRef,
			Skip,
			PageSize + 1
		);

		if (!RunGitCommand(Cmd, StdOut, StdErr, Rc, 20) || Rc != 0)
		{
			Page.ErrorMessage = StdErr.IsEmpty() ? StdOut : StdErr;
			return Page;
		}

		TArray<FString> Records;
		StdOut.ParseIntoArray(Records, TEXT("\x1e"), true);
		for (const FString& Rec : Records)
		{
			FVcsCommitDetails Details;
			if (GitHistoryInternal::ParseCommitRecord(Rec, Details))
			{
				Page.Commits.Add(MoveTemp(Details));
			}
		}

		if (Page.Commits.Num() > PageSize)
		{
			Page.bHasMore = true;
			Page.Commits.SetNum(PageSize);
		}
		Page.bSuccess = true;
		return Page;
	}

	// Search across entire selected ref scope in batches of 500 commits
	const int32 BatchSize = 500;
	int32 RawOffset = 0;
	int32 MatchedCount = 0;

	while (true)
	{
		FString StdOut, StdErr;
		int32 Rc = 0;
		const FString Cmd = FString::Printf(
			TEXT("log \"%s\" --skip=%d -n %d --date=iso-strict --pretty=format:\"%%x1e%%H%%x1f%%h%%x1f%%an%%x1f%%ae%%x1f%%aI%%x1f%%P%%x1f%%D%%x1f%%s%%x1f%%B\""),
			*TargetRef,
			RawOffset,
			BatchSize
		);

		if (!RunGitCommand(Cmd, StdOut, StdErr, Rc, 30) || Rc != 0)
		{
			Page.ErrorMessage = StdErr.IsEmpty() ? StdOut : StdErr;
			return Page;
		}

		TArray<FString> Records;
		StdOut.ParseIntoArray(Records, TEXT("\x1e"), true);
		if (Records.Num() == 0)
		{
			break;
		}

		for (const FString& Rec : Records)
		{
			FVcsCommitDetails Details;
			if (GitHistoryInternal::ParseCommitRecord(Rec, Details) && GitHistoryInternal::MatchesSearch(Details, SearchLower))
			{
				if (MatchedCount >= Skip)
				{
					if (Page.Commits.Num() < PageSize)
					{
						Page.Commits.Add(MoveTemp(Details));
					}
					else
					{
						Page.bHasMore = true;
						Page.bSuccess = true;
						return Page;
					}
				}
				++MatchedCount;
			}
		}

		if (Records.Num() < BatchSize)
		{
			break;
		}
		RawOffset += BatchSize;
	}

	Page.bSuccess = true;
	return Page;
}

bool FGitVcsProvider::GetCommitDetails(const FString& InRevisionId, FVcsCommitDetails& OutDetails)
{
	OutDetails = FVcsCommitDetails();
	if (!bIsInitialized && !Initialize())
	{
		OutDetails.ErrorMessage = TEXT("Git repository is not initialized.");
		return false;
	}

	const FString CleanRev = GitHistoryInternal::SanitizeRefName(InRevisionId);
	if (CleanRev.IsEmpty())
	{
		OutDetails.ErrorMessage = TEXT("Invalid revision identifier.");
		return false;
	}

	FString HeaderOut, HeaderErr;
	int32 HeaderRc = 0;
	const FString HeaderCmd = FString::Printf(
		TEXT("show --no-patch --date=iso-strict --pretty=format:\"%%H%%x1f%%h%%x1f%%an%%x1f%%ae%%x1f%%aI%%x1f%%P%%x1f%%D%%x1f%%s%%x1f%%B\" \"%s\""),
		*CleanRev
	);
	if (!RunGitCommand(HeaderCmd, HeaderOut, HeaderErr, HeaderRc, 15) || HeaderRc != 0)
	{
		OutDetails.ErrorMessage = HeaderErr.IsEmpty() ? HeaderOut : HeaderErr;
		return false;
	}

	if (!GitHistoryInternal::ParseCommitRecord(HeaderOut, OutDetails))
	{
		OutDetails.ErrorMessage = TEXT("Failed to parse commit metadata.");
		return false;
	}

	// Compare against first parent for merge commits, or --root for initial commit
	const FString DiffTreeCmd = (OutDetails.ParentIds.Num() > 1)
		? FString::Printf(TEXT("diff-tree --no-commit-id -r -M --name-status -z -m --first-parent \"%s\""), *OutDetails.RevisionId)
		: FString::Printf(TEXT("diff-tree --no-commit-id -r -M --name-status -z --root \"%s\""), *OutDetails.RevisionId);

	TArray<uint8> DiffBytes;
	FString DiffErr;
	int32 DiffRc = 0;
	if (!FVcsProcessHelper::RunProcessBinary(GitExecutablePath, DiffTreeCmd, RepositoryRoot, DiffBytes, DiffErr, DiffRc, 20) || DiffRc != 0)
	{
		OutDetails.ErrorMessage = DiffErr;
		return false;
	}

	TArray<FString> Tokens = GitVcsInternal::SplitNullDelimitedUtf8(DiffBytes);
	for (int32 i = 0; i < Tokens.Num(); ++i)
	{
		const FString& StatusTok = Tokens[i];
		if (StatusTok.IsEmpty())
		{
			continue;
		}

		const TCHAR Code = StatusTok[0];
		if ((Code == 'R' || Code == 'C') && (i + 2) < Tokens.Num())
		{
			FVcsCommitChangedFile File;
			File.OldRelativeFilePath = Tokens[++i];
			File.RelativeFilePath = Tokens[++i];
			FPaths::NormalizeFilename(File.OldRelativeFilePath);
			FPaths::NormalizeFilename(File.RelativeFilePath);
			File.Status = EVcsFileStatus::Renamed;
			OutDetails.ChangedFiles.Add(MoveTemp(File));
		}
		else if ((i + 1) < Tokens.Num())
		{
			FVcsCommitChangedFile File;
			File.RelativeFilePath = Tokens[++i];
			FPaths::NormalizeFilename(File.RelativeFilePath);
			if (Code == 'A') File.Status = EVcsFileStatus::Added;
			else if (Code == 'D') File.Status = EVcsFileStatus::Deleted;
			else File.Status = EVcsFileStatus::Modified;
			OutDetails.ChangedFiles.Add(MoveTemp(File));
		}
	}

	OutDetails.bSuccess = true;
	return true;
}

FVcsDiffResult FGitVcsProvider::GetFileDiffInRevision(
	const FString& InRevisionId,
	const FString& InFilePath,
	const FString& InParentRevisionId,
	const FString& InOldFilePath)
{
	FVcsDiffResult Result;
	Result.FilePath = InFilePath;

	if (!bIsInitialized && !Initialize())
	{
		Result.ErrorMessage = TEXT("Git repository is not initialized.");
		return Result;
	}

	const FString CleanRev = GitHistoryInternal::SanitizeRefName(InRevisionId);
	if (CleanRev.IsEmpty())
	{
		Result.ErrorMessage = TEXT("Invalid revision identifier.");
		return Result;
	}

	FString RelPath = GetRelativePathToRepo(InFilePath);
	FPaths::NormalizeFilename(RelPath);

	FString Ext = FPaths::GetExtension(RelPath).ToLower();
	if (Ext == TEXT("uasset") || Ext == TEXT("umap") || Ext == TEXT("png") || Ext == TEXT("fbx") ||
		Ext == TEXT("tga") || Ext == TEXT("wav") || Ext == TEXT("mp3") || Ext == TEXT("ogg") ||
		Ext == TEXT("uexp") || Ext == TEXT("ubulk") || Ext == TEXT("pak"))
	{
		Result.bIsBinary = true;
		Result.bSuccess = true;
		Result.ErrorMessage = (Ext == TEXT("uasset") || Ext == TEXT("umap"))
			? TEXT("Binary Unreal asset: click 'Visual Asset Diff' to compare revisions in Unreal Editor.")
			: FString::Printf(TEXT("Binary file (.%s): text line diff is not available for binary formats."), *Ext);
		return Result;
	}

	// Resolve parent revision (or empty tree SHA for first/root commit)
	FString ParentSpec = GitHistoryInternal::SanitizeRefName(InParentRevisionId);
	if (ParentSpec.IsEmpty())
	{
		FString ParentOut, ParentErr;
		int32 ParentRc = 0;
		if (RunGitCommand(FString::Printf(TEXT("rev-list --parents -n 1 \"%s\""), *CleanRev), ParentOut, ParentErr, ParentRc, 10) && ParentRc == 0)
		{
			TArray<FString> Tokens;
			ParentOut.TrimStartAndEnd().ParseIntoArrayWS(Tokens);
			if (Tokens.Num() >= 2)
			{
				ParentSpec = Tokens[1];
			}
		}
	}

	if (ParentSpec.IsEmpty())
	{
		// Git's well-known empty tree object SHA for diffing the root/initial commit
		ParentSpec = TEXT("4b825dc642cb6eb9a060e54bf8d69288fbee4904");
	}

	FString PathArgs = GitVcsInternal::QuotePath(RelPath);
	if (!InOldFilePath.IsEmpty() && InOldFilePath != RelPath)
	{
		FString RelOld = GetRelativePathToRepo(InOldFilePath);
		FPaths::NormalizeFilename(RelOld);
		PathArgs = GitVcsInternal::QuotePath(RelOld) + TEXT(" ") + GitVcsInternal::QuotePath(RelPath);
	}

	FString StdOut, StdErr;
	int32 Rc = 0;
	const FString Cmd = FString::Printf(TEXT("diff -M \"%s\" \"%s\" -- %s"), *ParentSpec, *CleanRev, *PathArgs);
	if (!RunGitCommand(Cmd, StdOut, StdErr, Rc, 20) || Rc != 0)
	{
		Result.ErrorMessage = StdErr.IsEmpty() ? TEXT("Failed to generate historical diff.") : StdErr;
		return Result;
	}

	Result.RawDiffText = StdOut;
	Result.bSuccess = true;
	ParseDiffOutput(StdOut, Result);
	return Result;
}

FVcsRefListResult FGitVcsProvider::GetRefs()
{
	FVcsRefListResult Result;
	if (!bIsInitialized && !Initialize())
	{
		Result.ErrorMessage = TEXT("Git repository is not initialized.");
		return Result;
	}

	// Detect current branch vs Detached HEAD
	{
		FString SymOut, SymErr;
		int32 SymRc = 0;
		if (RunGitCommand(TEXT("symbolic-ref --quiet --short HEAD"), SymOut, SymErr, SymRc, 10) && SymRc == 0)
		{
			Result.bIsDetachedHead = false;
			Result.CurrentBranch = SymOut.TrimStartAndEnd();
		}
		else
		{
			FString HeadOut, HeadErr;
			int32 HeadRc = 0;
			if (RunGitCommand(TEXT("rev-parse --short HEAD"), HeadOut, HeadErr, HeadRc, 10) && HeadRc == 0)
			{
				Result.bIsDetachedHead = true;
				Result.HeadCommitId = HeadOut.TrimStartAndEnd();
				Result.CurrentBranch = FString::Printf(TEXT("HEAD detached at %s"), *Result.HeadCommitId);
			}
		}
	}

	FString StdOut, StdErr;
	int32 Rc = 0;
	const FString Cmd = TEXT("for-each-ref --format=\"%(refname)%09%(refname:short)%09%(objectname:short)%09%(HEAD)%09%(upstream:short)%09%(upstream:track)%09%(creatordate:iso-strict)%09%(subject)\" refs/heads refs/remotes refs/tags");
	if (!RunGitCommand(Cmd, StdOut, StdErr, Rc, 15) || Rc != 0)
	{
		Result.ErrorMessage = StdErr.IsEmpty() ? StdOut : StdErr;
		return Result;
	}

	TArray<FString> Lines;
	StdOut.ParseIntoArrayLines(Lines, true);

	for (const FString& Line : Lines)
	{
		TArray<FString> Fields;
		Line.ParseIntoArray(Fields, TEXT("\t"), false);
		if (Fields.Num() < 3)
		{
			continue;
		}

		const FString FullRef = Fields[0].TrimStartAndEnd();
		const FString ShortRef = Fields[1].TrimStartAndEnd();
		if (ShortRef.EndsWith(TEXT("/HEAD")))
		{
			continue;
		}

		FVcsRefEntry Entry;
		Entry.Name = ShortRef;
		Entry.ShortCommitId = Fields[2].TrimStartAndEnd();
		Entry.bIsCurrentBranch = (Fields.Num() > 3 && Fields[3].TrimStartAndEnd() == TEXT("*"));

		if (FullRef.StartsWith(TEXT("refs/heads/")))
		{
			Entry.RefType = EVcsRefType::LocalBranch;
		}
		else if (FullRef.StartsWith(TEXT("refs/remotes/")))
		{
			Entry.RefType = EVcsRefType::RemoteBranch;
		}
		else if (FullRef.StartsWith(TEXT("refs/tags/")))
		{
			Entry.RefType = EVcsRefType::Tag;
		}

		if (Fields.Num() > 4)
		{
			Entry.UpstreamName = Fields[4].TrimStartAndEnd();
			Entry.bHasUpstream = !Entry.UpstreamName.IsEmpty();
		}

		if (Entry.bHasUpstream && Fields.Num() > 5)
		{
			FString Track = Fields[5];
			int32 AheadIdx = Track.Find(TEXT("ahead "));
			if (AheadIdx != INDEX_NONE)
			{
				Entry.CommitsAhead = FCString::Atoi(*Track.RightChop(AheadIdx + 6));
			}
			int32 BehindIdx = Track.Find(TEXT("behind "));
			if (BehindIdx != INDEX_NONE)
			{
				Entry.CommitsBehind = FCString::Atoi(*Track.RightChop(BehindIdx + 7));
			}
		}

		if (Fields.Num() > 6)
		{
			FDateTime::ParseIso8601(*Fields[6].TrimStartAndEnd(), Entry.Date);
		}
		if (Fields.Num() > 7)
		{
			Entry.Subject = Fields[7].TrimStartAndEnd();
		}

		Result.Refs.Add(MoveTemp(Entry));
	}

	Result.bSuccess = true;
	return Result;
}
