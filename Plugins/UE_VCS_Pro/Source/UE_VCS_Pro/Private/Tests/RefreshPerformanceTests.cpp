// Copyright CyronicStudio. All Rights Reserved.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Providers/GitVcsProvider.h"
#include "Core/VcsSnapshotCache.h"
#include "Utils/VcsProcessHelper.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RefreshBenchHelpers
{
	struct FBenchGitRepo
	{
		FString RepoDir;
		FGitVcsProvider Provider;

		FBenchGitRepo()
		{
			RepoDir = FPaths::Combine(
				FPaths::ProjectSavedDir(),
				TEXT("UEVCSPro"),
				TEXT("BenchRepos"),
				FGuid::NewGuid().ToString(EGuidFormats::Digits)
			);
			FPaths::NormalizeDirectoryName(RepoDir);
			IFileManager::Get().MakeDirectory(*RepoDir, true);
		}

		~FBenchGitRepo()
		{
			if (!RepoDir.IsEmpty() && FPaths::DirectoryExists(RepoDir))
			{
				IFileManager::Get().DeleteDirectory(*RepoDir, false, true);
			}
		}

		bool InitWithChangedFiles(int32 NumChangedFiles)
		{
			const FString GitExe = FVcsProcessHelper::FindExecutable(TEXT("git"));
			FString StdOut, StdErr;
			int32 Rc = 0;
			if (!FVcsProcessHelper::RunProcess(GitExe, TEXT("init"), RepoDir, StdOut, StdErr, Rc, 15) || Rc != 0)
			{
				return false;
			}
			FVcsProcessHelper::RunProcess(GitExe, TEXT("config user.name \"Bench User\""), RepoDir, StdOut, StdErr, Rc, 10);
			FVcsProcessHelper::RunProcess(GitExe, TEXT("config user.email \"bench@uevcspro.local\""), RepoDir, StdOut, StdErr, Rc, 10);

			// Realistic Unreal .gitignore
			FFileHelper::SaveStringToFile(
				TEXT("Saved/\nIntermediate/\nDerivedDataCache/\n*.log\n"),
				*FPaths::Combine(RepoDir, TEXT(".gitignore")),
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM
			);
			FFileHelper::SaveStringToFile(
				TEXT("base"),
				*FPaths::Combine(RepoDir, TEXT("README.md")),
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM
			);
			FVcsProcessHelper::RunProcess(GitExe, TEXT("add .gitignore README.md"), RepoDir, StdOut, StdErr, Rc, 15);
			FVcsProcessHelper::RunProcess(GitExe, TEXT("commit -m \"Init\""), RepoDir, StdOut, StdErr, Rc, 15);

			// Create NumChangedFiles untracked/external-actor-style files
			for (int32 i = 0; i < NumChangedFiles; ++i)
			{
				FString Rel = FString::Printf(TEXT("Content/__ExternalActors__/TestMap/Sub%02d/Actor_%04d.uasset"), i % 10, i);
				FString Full = FPaths::Combine(RepoDir, Rel);
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(Full), true);
				FFileHelper::SaveStringToFile(TEXT("actor_payload"), *Full, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			}

			return Provider.InitializeForDirectory(RepoDir);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGitPorcelainV2SnapshotTest,
	"UE_VCS_Pro.Git.Refresh.PorcelainV2SnapshotAndGeneration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FGitPorcelainV2SnapshotTest::RunTest(const FString& Parameters)
{
	RefreshBenchHelpers::FBenchGitRepo Repo;
	TestTrue(TEXT("Bench repo initialized"), Repo.InitWithChangedFiles(5));

	FVcsStatus Status;
	TArray<FVcsFileState> Files;
	const bool bOk = Repo.Provider.GetRepositorySnapshot(Status, Files);
	TestTrue(TEXT("GetRepositorySnapshot succeeded"), bOk);
	TestTrue(TEXT("Branch detected"), !Status.CurrentBranch.IsEmpty() && Status.CurrentBranch != TEXT("Unknown"));
	TestEqual(TEXT("UserName cached from git config"), Status.UserName, FString(TEXT("Bench User")));
	TestEqual(TEXT("5 changed files detected"), Files.Num(), 5);

	// Test generation bump invalidates stale results
	const uint64 Gen1 = FVcsSnapshotCache::Get().InvalidateAndBumpGeneration();
	const uint64 Gen2 = FVcsSnapshotCache::Get().InvalidateAndBumpGeneration();
	TestTrue(TEXT("Generation monotonically increases"), Gen2 > Gen1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGitRefreshBenchmarkTest,
	"UE_VCS_Pro.Git.Refresh.BenchmarkBeforeAfter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FGitRefreshBenchmarkTest::RunTest(const FString& Parameters)
{
	const TArray<int32> Sizes = { 100, 1000 };
	const FString GitExe = FVcsProcessHelper::FindExecutable(TEXT("git"));

	for (int32 Count : Sizes)
	{
		RefreshBenchHelpers::FBenchGitRepo Repo;
		TestTrue(FString::Printf(TEXT("Repo initialized with %d files"), Count), Repo.InitWithChangedFiles(Count));

		// Measure BEFORE pattern: separate --version + rev-parse + rev-list + config + diff-filter=U + status v1
		const double BeforeStart = FPlatformTime::Seconds();
		{
			FString Out, Err;
			int32 Rc = 0;
			FVcsProcessHelper::RunProcess(GitExe, TEXT("--version"), Repo.RepoDir, Out, Err, Rc, 10);
			FVcsProcessHelper::RunProcess(GitExe, TEXT("rev-parse --abbrev-ref HEAD"), Repo.RepoDir, Out, Err, Rc, 10);
			FVcsProcessHelper::RunProcess(GitExe, TEXT("rev-list --left-right --count HEAD...@{u}"), Repo.RepoDir, Out, Err, Rc, 10);
			FVcsProcessHelper::RunProcess(GitExe, TEXT("config user.name"), Repo.RepoDir, Out, Err, Rc, 10);
			FVcsProcessHelper::RunProcess(GitExe, TEXT("diff --name-only --diff-filter=U"), Repo.RepoDir, Out, Err, Rc, 10);
			FVcsProcessHelper::RunProcess(GitExe, TEXT("status --porcelain=v1 -uall"), Repo.RepoDir, Out, Err, Rc, 20);
		}
		const double BeforeMs = (FPlatformTime::Seconds() - BeforeStart) * 1000.0;

		// Measure AFTER pattern: single consolidated GetRepositorySnapshot (1 git process)
		const double AfterStart = FPlatformTime::Seconds();
		FVcsStatus Status;
		TArray<FVcsFileState> Files;
		TestTrue(TEXT("Consolidated snapshot succeeded"), Repo.Provider.GetRepositorySnapshot(Status, Files));
		const double AfterMs = (FPlatformTime::Seconds() - AfterStart) * 1000.0;

		TestEqual(FString::Printf(TEXT("All %d files parsed"), Count), Files.Num(), Count);

		UE_LOG(LogTemp, Display, TEXT("[UE_VCS_Pro Benchmark | Disposable Git Repo | %d changed files] Before: 6 commands in %.2f ms | After: 1 command in %.2f ms"),
			Count, BeforeMs, AfterMs);
		AddInfo(FString::Printf(TEXT("Repo %d files: Before=6 cmds (%.2f ms), After=1 cmd (%.2f ms)"), Count, BeforeMs, AfterMs));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
