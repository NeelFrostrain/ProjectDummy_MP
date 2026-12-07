// Copyright CyronicStudio. All Rights Reserved.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Providers/GitVcsProvider.h"
#include "Utils/VcsProcessHelper.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace GitSafetyTestHelpers
{
	struct FDisposableGitRepo
	{
		FString RepoDir;
		FGitVcsProvider Provider;

		FDisposableGitRepo()
		{
			RepoDir = FPaths::Combine(
				FPaths::ProjectSavedDir(),
				TEXT("UEVCSPro"),
				TEXT("TestRepos"),
				FGuid::NewGuid().ToString(EGuidFormats::Digits)
			);
			FPaths::NormalizeDirectoryName(RepoDir);
			IFileManager::Get().MakeDirectory(*RepoDir, true);
		}

		~FDisposableGitRepo()
		{
			if (!RepoDir.IsEmpty() && FPaths::DirectoryExists(RepoDir))
			{
				IFileManager::Get().DeleteDirectory(*RepoDir, false, true);
			}
		}

		bool Init(bool bCreateInitialCommit = true)
		{
			FString StdOut, StdErr;
			int32 Rc = 0;
			const FString GitExe = FVcsProcessHelper::FindExecutable(TEXT("git"));
			if (!FVcsProcessHelper::RunProcess(GitExe, TEXT("init"), RepoDir, StdOut, StdErr, Rc, 15) || Rc != 0)
			{
				return false;
			}
			FVcsProcessHelper::RunProcess(GitExe, TEXT("config user.name \"UEVCSPro Test\""), RepoDir, StdOut, StdErr, Rc, 10);
			FVcsProcessHelper::RunProcess(GitExe, TEXT("config user.email \"test@uevcspro.local\""), RepoDir, StdOut, StdErr, Rc, 10);

			if (bCreateInitialCommit)
			{
				WriteFile(TEXT("base.txt"), TEXT("base\n"));
				RunGit(TEXT("add base.txt"));
				RunGit(TEXT("commit -m \"Initial commit\""));
			}

			return Provider.InitializeForDirectory(RepoDir);
		}

		bool RunGit(const FString& Args, FString* OutStdOut = nullptr, FString* OutStdErr = nullptr, int32* OutRc = nullptr) const
		{
			FString LocalOut, LocalErr;
			int32 LocalRc = 0;
			const FString GitExe = FVcsProcessHelper::FindExecutable(TEXT("git"));
			const bool bOk = FVcsProcessHelper::RunProcess(GitExe, Args, RepoDir, LocalOut, LocalErr, LocalRc, 15);
			if (OutStdOut) *OutStdOut = LocalOut;
			if (OutStdErr) *OutStdErr = LocalErr;
			if (OutRc) *OutRc = LocalRc;
			return bOk;
		}

		FString FullPath(const FString& RelPath) const
		{
			FString P = FPaths::Combine(RepoDir, RelPath);
			FPaths::NormalizeFilename(P);
			return P;
		}

		bool WriteFile(const FString& RelPath, const FString& Content) const
		{
			return FFileHelper::SaveStringToFile(Content, *FullPath(RelPath), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}

		bool WriteBinaryFile(const FString& RelPath, const TArray<uint8>& Bytes) const
		{
			return FFileHelper::SaveArrayToFile(Bytes, *FullPath(RelPath));
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGitSelectedSubmitPreservesStagedTest,
	"UE_VCS_Pro.Git.Safety.SelectedSubmitPreservesUnrelatedStaged",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FGitSelectedSubmitPreservesStagedTest::RunTest(const FString& Parameters)
{
	GitSafetyTestHelpers::FDisposableGitRepo Repo;
	TestTrue(TEXT("Disposable repo initialized"), Repo.Init(true));

	// Setup tracked files for modification, deletion, rename, and partial staging
	Repo.WriteFile(TEXT("selected_mod.txt"), TEXT("v1\n"));
	Repo.WriteFile(TEXT("selected_del.txt"), TEXT("delete me\n"));
	Repo.WriteFile(TEXT("old_name.txt"), TEXT("rename content\n"));
	Repo.WriteFile(TEXT("partial.txt"), TEXT("line1\n"));
	Repo.WriteFile(TEXT("unrelated.txt"), TEXT("unrelated v1\n"));
	Repo.RunGit(TEXT("add ."));
	Repo.RunGit(TEXT("commit -m \"Seed files\""));

	// Stage unrelated.txt (must NOT be committed!)
	Repo.WriteFile(TEXT("unrelated.txt"), TEXT("unrelated STAGED\n"));
	Repo.RunGit(TEXT("add unrelated.txt"));

	// Partially stage partial.txt (staged change + unstaged change)
	Repo.WriteFile(TEXT("partial.txt"), TEXT("line1\nline2_staged\n"));
	Repo.RunGit(TEXT("add partial.txt"));
	Repo.WriteFile(TEXT("partial.txt"), TEXT("line1\nline2_staged\nline3_unstaged\n"));

	// Modify, add untracked, delete, and rename selected files
	Repo.WriteFile(TEXT("selected_mod.txt"), TEXT("v2\n"));
	Repo.WriteFile(TEXT("selected_new.txt"), TEXT("brand new\n"));
	IFileManager::Get().Delete(*Repo.FullPath(TEXT("selected_del.txt")), false, true);
	Repo.RunGit(TEXT("mv old_name.txt new_name.txt"));

	TArray<FString> SelectedFiles = {
		Repo.FullPath(TEXT("selected_mod.txt")),
		Repo.FullPath(TEXT("selected_new.txt")),
		Repo.FullPath(TEXT("selected_del.txt")),
		Repo.FullPath(TEXT("new_name.txt")),
		Repo.FullPath(TEXT("partial.txt"))
	};

	FString OutError, OutCommitId;
	const bool bSubmitted = Repo.Provider.Submit(SelectedFiles, TEXT("Commit only selected changes"), OutError, OutCommitId);
	TestTrue(FString::Printf(TEXT("Submit succeeded (err: %s)"), *OutError), bSubmitted);
	TestFalse(TEXT("CommitId is non-empty"), OutCommitId.IsEmpty());

	// Verify HEAD commit contains ONLY selected changes and NOT unrelated.txt
	FString ShowOut;
	Repo.RunGit(TEXT("show --name-status --pretty=\"\" HEAD"), &ShowOut);
	TestFalse(TEXT("HEAD commit must not include unrelated.txt"), ShowOut.Contains(TEXT("unrelated.txt")));
	TestTrue(TEXT("HEAD commit includes selected_mod.txt"), ShowOut.Contains(TEXT("selected_mod.txt")));
	TestTrue(TEXT("HEAD commit includes selected_new.txt"), ShowOut.Contains(TEXT("selected_new.txt")));
	TestTrue(TEXT("HEAD commit includes selected_del.txt"), ShowOut.Contains(TEXT("selected_del.txt")));
	TestTrue(TEXT("HEAD commit includes new_name.txt"), ShowOut.Contains(TEXT("new_name.txt")));
	TestTrue(TEXT("HEAD commit includes partial.txt"), ShowOut.Contains(TEXT("partial.txt")));

	// Verify partial.txt committed full working-tree content
	FString PartialAtHead;
	Repo.RunGit(TEXT("show HEAD:partial.txt"), &PartialAtHead);
	TestTrue(TEXT("partial.txt at HEAD has unstaged line3 too"), PartialAtHead.Contains(TEXT("line3_unstaged")));

	// Verify unrelated.txt is STILL staged in the real index
	FString CachedOut;
	Repo.RunGit(TEXT("diff --cached --name-only"), &CachedOut);
	TestEqual(TEXT("Only unrelated.txt remains staged in real index"), CachedOut.TrimStartAndEnd(), FString(TEXT("unrelated.txt")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGitUnbornAndHookFailureSubmitTest,
	"UE_VCS_Pro.Git.Safety.UnbornBranchAndHookFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FGitUnbornAndHookFailureSubmitTest::RunTest(const FString& Parameters)
{
	// 1. Unborn branch test
	{
		GitSafetyTestHelpers::FDisposableGitRepo Repo;
		TestTrue(TEXT("Unborn repo initialized"), Repo.Init(false));

		Repo.WriteFile(TEXT("unrelated_unborn.txt"), TEXT("keep staged\n"));
		Repo.RunGit(TEXT("add unrelated_unborn.txt"));
		Repo.WriteFile(TEXT("first.txt"), TEXT("first commit\n"));

		FString OutError, OutCommitId;
		const bool bOk = Repo.Provider.Submit({ Repo.FullPath(TEXT("first.txt")) }, TEXT("Initial selected commit"), OutError, OutCommitId);
		TestTrue(FString::Printf(TEXT("Unborn submit succeeded (err: %s)"), *OutError), bOk);

		FString ShowOut;
		Repo.RunGit(TEXT("show --name-only --pretty=\"\" HEAD"), &ShowOut);
		TestTrue(TEXT("Unborn HEAD contains first.txt"), ShowOut.Contains(TEXT("first.txt")));
		TestFalse(TEXT("Unborn HEAD excludes unrelated_unborn.txt"), ShowOut.Contains(TEXT("unrelated_unborn.txt")));

		FString CachedOut;
		Repo.RunGit(TEXT("diff --cached --name-only"), &CachedOut);
		TestEqual(TEXT("unrelated_unborn.txt remains staged"), CachedOut.TrimStartAndEnd(), FString(TEXT("unrelated_unborn.txt")));
	}

	// 2. Pre-commit hook failure test
	{
		GitSafetyTestHelpers::FDisposableGitRepo Repo;
		TestTrue(TEXT("Hook repo initialized"), Repo.Init(true));

		const FString HookPath = Repo.FullPath(TEXT(".git/hooks/pre-commit"));
		Repo.WriteFile(TEXT(".git/hooks/pre-commit"), TEXT("#!/bin/sh\necho \"Hook rejected commit\" >&2\nexit 1\n"));

		Repo.WriteFile(TEXT("unrelated.txt"), TEXT("staged\n"));
		Repo.RunGit(TEXT("add unrelated.txt"));
		Repo.WriteFile(TEXT("selected.txt"), TEXT("selected\n"));

		FString HeadBefore;
		Repo.RunGit(TEXT("rev-parse HEAD"), &HeadBefore);

		FString OutError, OutCommitId;
		const bool bOk = Repo.Provider.Submit({ Repo.FullPath(TEXT("selected.txt")) }, TEXT("Should fail hook"), OutError, OutCommitId);
		TestFalse(TEXT("Submit must fail when pre-commit hook fails"), bOk);
		TestTrue(TEXT("Error surfaces hook failure"), OutError.Contains(TEXT("Hook rejected commit")) || OutError.Contains(TEXT("failed")));

		FString HeadAfter;
		Repo.RunGit(TEXT("rev-parse HEAD"), &HeadAfter);
		TestEqual(TEXT("HEAD unchanged after hook failure"), HeadAfter.TrimStartAndEnd(), HeadBefore.TrimStartAndEnd());

		FString CachedOut;
		Repo.RunGit(TEXT("diff --cached --name-only"), &CachedOut);
		TestEqual(TEXT("unrelated.txt still staged after hook failure"), CachedOut.TrimStartAndEnd(), FString(TEXT("unrelated.txt")));
		TestTrue(TEXT("selected.txt still exists on disk"), FPaths::FileExists(Repo.FullPath(TEXT("selected.txt"))));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGitRevertSeparationAndBackupTest,
	"UE_VCS_Pro.Git.Safety.RevertSeparationAndUntrackedBackup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FGitRevertSeparationAndBackupTest::RunTest(const FString& Parameters)
{
	GitSafetyTestHelpers::FDisposableGitRepo Repo;
	TestTrue(TEXT("Revert repo initialized"), Repo.Init(true));

	Repo.WriteFile(TEXT("tracked.txt"), TEXT("original\n"));
	Repo.RunGit(TEXT("add tracked.txt"));
	Repo.RunGit(TEXT("commit -m \"Add tracked.txt\""));

	Repo.WriteFile(TEXT("tracked.txt"), TEXT("modified\n"));
	Repo.WriteFile(TEXT("newly_added.txt"), TEXT("keep me on disk\n"));
	Repo.RunGit(TEXT("add newly_added.txt"));
	Repo.WriteFile(TEXT("untracked.txt"), TEXT("untracked payload\n"));

	FVcsRevertPreview Preview;
	const bool bPreviewOk = Repo.Provider.PreviewRevert({
		Repo.FullPath(TEXT("tracked.txt")),
		Repo.FullPath(TEXT("newly_added.txt")),
		Repo.FullPath(TEXT("untracked.txt"))
	}, Preview);

	TestTrue(TEXT("PreviewRevert succeeded"), bPreviewOk);
	TestEqual(TEXT("2 tracked files classified"), Preview.TrackedFiles.Num(), 2);
	TestEqual(TEXT("1 untracked file classified"), Preview.UntrackedFiles.Num(), 1);
	TestEqual(TEXT("0 unclassified files"), Preview.UnclassifiedFiles.Num(), 0);

	// Revert tracked only
	FVcsRevertResult TrackedResult;
	TestTrue(TEXT("RevertTrackedFiles succeeded"), Repo.Provider.RevertTrackedFiles(Preview.TrackedFiles, TrackedResult));

	FString TrackedContent;
	FFileHelper::LoadFileToString(TrackedContent, *Repo.FullPath(TEXT("tracked.txt")));
	TrackedContent.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
	TestEqual(TEXT("tracked.txt restored to HEAD"), TrackedContent, FString(TEXT("original\n")));
	TestTrue(TEXT("newly_added.txt unstaged but preserved on disk"), FPaths::FileExists(Repo.FullPath(TEXT("newly_added.txt"))));
	TestTrue(TEXT("untracked.txt untouched by tracked revert"), FPaths::FileExists(Repo.FullPath(TEXT("untracked.txt"))));

	// Remove untracked with recovery backup
	FVcsRevertResult UntrackedResult;
	TestTrue(TEXT("RemoveUntrackedFiles succeeded"), Repo.Provider.RemoveUntrackedFiles(Preview.UntrackedFiles, true, UntrackedResult));
	TestFalse(TEXT("untracked.txt removed from working tree"), FPaths::FileExists(Repo.FullPath(TEXT("untracked.txt"))));
	TestEqual(TEXT("1 recovery backup created"), UntrackedResult.BackedUpUntrackedFiles.Num(), 1);
	if (UntrackedResult.BackedUpUntrackedFiles.Num() == 1)
	{
		FString BackupContent;
		FFileHelper::LoadFileToString(BackupContent, *UntrackedResult.BackedUpUntrackedFiles[0]);
		BackupContent.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		TestEqual(TEXT("Recovery backup matches untracked content"), BackupContent, FString(TEXT("untracked payload\n")));
		IFileManager::Get().DeleteDirectory(*UntrackedResult.BackupDirectory, false, true);
	}

	// Unclassified path must stop and fail
	FVcsRevertPreview BadPreview;
	TestFalse(
		TEXT("Unclassified non-existent path must fail classification"),
		Repo.Provider.PreviewRevert({ Repo.FullPath(TEXT("does_not_exist_anywhere.txt")) }, BadPreview)
	);
	TestFalse(TEXT("bClassificationSucceeded must be false"), BadPreview.bClassificationSucceeded);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGitDumpRevisionAndTimeoutTest,
	"UE_VCS_Pro.Git.Safety.DumpRevisionLfsAndTimeout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FGitDumpRevisionAndTimeoutTest::RunTest(const FString& Parameters)
{
	GitSafetyTestHelpers::FDisposableGitRepo Repo;
	TestTrue(TEXT("Dump repo initialized"), Repo.Init(true));

	TArray<uint8> V1Bytes = { 0xC1, 0x83, 0x2A, 0x9E, 0x01, 0x02, 0x03 };
	TArray<uint8> V2Bytes = { 0xC1, 0x83, 0x2A, 0x9E, 0x09, 0x08, 0x07 };
	Repo.WriteBinaryFile(TEXT("asset.uasset"), V1Bytes);
	Repo.RunGit(TEXT("add asset.uasset"));
	Repo.RunGit(TEXT("commit -m \"v1\""));

	FString V1Rev;
	Repo.RunGit(TEXT("rev-parse HEAD"), &V1Rev);
	V1Rev.TrimStartAndEndInline();

	Repo.WriteBinaryFile(TEXT("asset.uasset"), V2Bytes);
	Repo.RunGit(TEXT("add asset.uasset"));
	Repo.RunGit(TEXT("commit -m \"v2\""));

	// 1. Valid binary export to unique temp path
	const FString TempOut = FVcsProcessHelper::CreateUniqueTempFilePath(TEXT("TestRev"), TEXT(".uasset"));
	FString ExportErr;
	TestTrue(TEXT("DumpRevisionToFile v1 succeeded"), Repo.Provider.DumpRevisionToFile(Repo.FullPath(TEXT("asset.uasset")), V1Rev, TempOut, ExportErr));

	TArray<uint8> LoadedV1;
	FFileHelper::LoadFileToArray(LoadedV1, *TempOut);
	TestEqual(TEXT("Exported binary size matches v1"), LoadedV1.Num(), V1Bytes.Num());
	IFileManager::Get().Delete(*TempOut, false, true);

	// 2. Failed export must NOT truncate existing target file
	const FString ProtectedTarget = FVcsProcessHelper::CreateUniqueTempFilePath(TEXT("Protected"), TEXT(".uasset"));
	FFileHelper::SaveArrayToFile(V2Bytes, *ProtectedTarget);
	FString BadErr;
	TestFalse(TEXT("DumpRevisionToFile for missing rev fails"), Repo.Provider.DumpRevisionToFile(Repo.FullPath(TEXT("asset.uasset")), TEXT("0000000deadbeef"), ProtectedTarget, BadErr));
	TArray<uint8> ProtectedAfter;
	FFileHelper::LoadFileToArray(ProtectedAfter, *ProtectedTarget);
	TestEqual(TEXT("Existing target file not truncated on failed export"), ProtectedAfter.Num(), V2Bytes.Num());
	IFileManager::Get().Delete(*ProtectedTarget, false, true);

	// 3. LFS pointer without local object must fail clearly
	Repo.WriteFile(TEXT("lfs_asset.uasset"), TEXT("version https://git-lfs.github.com/spec/v1\noid sha256:4d7a214614ab2935c943f9e0ff69d22eadbb8f32b1258daaa5e2ca24d17e2393\nsize 12345\n"));
	Repo.RunGit(TEXT("add lfs_asset.uasset"));
	Repo.RunGit(TEXT("commit -m \"LFS pointer\""));
	const FString LfsOut = FVcsProcessHelper::CreateUniqueTempFilePath(TEXT("LfsTest"), TEXT(".uasset"));
	FString LfsErr;
	TestFalse(TEXT("Unmaterialized LFS pointer must fail DumpRevisionToFile"), Repo.Provider.DumpRevisionToFile(Repo.FullPath(TEXT("lfs_asset.uasset")), TEXT("HEAD"), LfsOut, LfsErr));
	TestTrue(TEXT("LFS error mentions LFS pointer"), LfsErr.Contains(TEXT("LFS")));
	IFileManager::Get().Delete(*LfsOut, false, true);

	// 4. Process timeout enforcement
#if PLATFORM_WINDOWS
	FString TimeoutOut, TimeoutErr;
	int32 TimeoutRc = 0;
	bool bTimedOut = false;
	const bool bRunOk = FVcsProcessHelper::RunProcess(
		TEXT("powershell.exe"),
		TEXT("-NoProfile -Command \"Start-Sleep -Seconds 10\""),
		Repo.RepoDir,
		TimeoutOut,
		TimeoutErr,
		TimeoutRc,
		1,
		nullptr,
		nullptr,
		&bTimedOut
	);
	TestFalse(TEXT("Timed-out process must return false"), bRunOk);
	TestTrue(TEXT("bTimedOut flag must be true"), bTimedOut);
#endif

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
