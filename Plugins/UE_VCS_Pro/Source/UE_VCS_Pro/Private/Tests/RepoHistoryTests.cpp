// Copyright CyronicStudio. All Rights Reserved.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "HAL/FileManager.h"
#include "Providers/GitVcsProvider.h"
#include "Utils/VcsProcessHelper.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RepoHistoryTestHelpers
{
	struct FDisposableHistoryRepo
	{
		FString RepoDir;
		FGitVcsProvider Provider;

		FDisposableHistoryRepo()
		{
			RepoDir = FPaths::Combine(
				FPaths::ProjectSavedDir(),
				TEXT("UEVCSPro"),
				TEXT("HistTestRepos"),
				FGuid::NewGuid().ToString(EGuidFormats::Digits)
			);
			FPaths::NormalizeDirectoryName(RepoDir);
			IFileManager::Get().MakeDirectory(*RepoDir, true);
		}

		~FDisposableHistoryRepo()
		{
			if (!RepoDir.IsEmpty() && FPaths::DirectoryExists(RepoDir))
			{
				IFileManager::Get().DeleteDirectory(*RepoDir, false, true);
			}
		}

		bool RunGit(const FString& Args, FString* OutStdOut = nullptr) const
		{
			FString LocalOut, LocalErr;
			int32 LocalRc = 0;
			const FString GitExe = FVcsProcessHelper::FindExecutable(TEXT("git"));
			const bool bOk = FVcsProcessHelper::RunProcess(GitExe, Args, RepoDir, LocalOut, LocalErr, LocalRc, 20);
			if (OutStdOut) *OutStdOut = LocalOut;
			return bOk && LocalRc == 0;
		}

		bool InitEmpty()
		{
			if (!RunGit(TEXT("init"))) return false;
			RunGit(TEXT("config user.name \"History Tester\""));
			RunGit(TEXT("config user.email \"hist@uevcspro.local\""));
			return Provider.InitializeForDirectory(RepoDir);
		}

		bool WriteFile(const FString& RelPath, const FString& Content) const
		{
			FString Full = FPaths::Combine(RepoDir, RelPath);
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(Full), true);
			return FFileHelper::SaveStringToFile(Content, *Full, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGitRepoHistoryPagingAndSearchTest,
	"UE_VCS_Pro.Git.RepoHistory.PagingSearchAndTagScope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FGitRepoHistoryPagingAndSearchTest::RunTest(const FString& Parameters)
{
	RepoHistoryTestHelpers::FDisposableHistoryRepo Repo;
	TestTrue(TEXT("Repo initialized"), Repo.InitEmpty());

	// 1. Empty repo check
	{
		FVcsRepoHistoryQuery EmptyQuery;
		FVcsRepoHistoryPage EmptyPage = Repo.Provider.GetRepositoryHistory(EmptyQuery);
		TestTrue(TEXT("Empty repo query succeeds"), EmptyPage.bSuccess);
		TestTrue(TEXT("bIsEmptyRepo is true"), EmptyPage.bIsEmptyRepo);
		TestEqual(TEXT("0 commits in empty repo"), EmptyPage.Commits.Num(), 0);

		FVcsRefListResult EmptyRefs = Repo.Provider.GetRefs();
		TestTrue(TEXT("Empty GetRefs succeeds"), EmptyRefs.bSuccess);
		TestEqual(TEXT("0 refs in empty repo"), EmptyRefs.Refs.Num(), 0);
	}

	// 2. Create 65 commits (commit #5 has a unique searchable marker + multiline body, commit #10 gets tag v1.0.0)
	FString TargetRev5;
	for (int32 i = 1; i <= 65; ++i)
	{
		Repo.WriteFile(TEXT("log.txt"), FString::Printf(TEXT("entry %d\n"), i));
		Repo.RunGit(TEXT("add log.txt"));
		if (i == 5)
		{
			const FString MsgFile = FVcsProcessHelper::CreateUniqueTempFilePath(TEXT("MultilineMsg"), TEXT(".txt"));
			FFileHelper::SaveStringToFile(
				TEXT("old_target_commit subject\n\nDetailed second line\nThird line"),
				*MsgFile,
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM
			);
			Repo.RunGit(FString::Printf(TEXT("commit -F \"%s\""), *MsgFile));
			IFileManager::Get().Delete(*MsgFile, false, true);
			Repo.RunGit(TEXT("rev-parse HEAD"), &TargetRev5);
			TargetRev5.TrimStartAndEndInline();
		}
		else
		{
			Repo.RunGit(FString::Printf(TEXT("commit -m \"Commit %02d\""), i));
		}

		if (i == 10)
		{
			Repo.RunGit(TEXT("tag v1.0.0"));
		}
	}

	// 3. Paging on clean working copy
	FVcsRepoHistoryQuery Page1Query;
	Page1Query.Skip = 0;
	Page1Query.MaxCount = 25;
	FVcsRepoHistoryPage Page1 = Repo.Provider.GetRepositoryHistory(Page1Query);
	TestTrue(TEXT("Page 1 succeeded"), Page1.bSuccess);
	TestEqual(TEXT("Page 1 has 25 commits"), Page1.Commits.Num(), 25);
	TestTrue(TEXT("Page 1 hasMore is true"), Page1.bHasMore);

	FVcsRepoHistoryQuery Page3Query;
	Page3Query.Skip = 50;
	Page3Query.MaxCount = 25;
	FVcsRepoHistoryPage Page3 = Repo.Provider.GetRepositoryHistory(Page3Query);
	TestTrue(TEXT("Page 3 succeeded"), Page3.bSuccess);
	TestEqual(TEXT("Page 3 has remaining 15 commits"), Page3.Commits.Num(), 15);
	TestFalse(TEXT("Page 3 hasMore is false"), Page3.bHasMore);

	// 4. Search beyond first page (commit #5) by message, author, and SHA
	FVcsRepoHistoryQuery SearchQuery;
	SearchQuery.SearchQuery = TEXT("old_target_commit");
	SearchQuery.MaxCount = 25;
	FVcsRepoHistoryPage SearchRes = Repo.Provider.GetRepositoryHistory(SearchQuery);
	TestTrue(TEXT("Search succeeded"), SearchRes.bSuccess);
	TestEqual(TEXT("Search found 1 commit beyond page 1"), SearchRes.Commits.Num(), 1);
	if (SearchRes.Commits.Num() == 1)
	{
		TestEqual(TEXT("Matched commit SHA is #5"), SearchRes.Commits[0].RevisionId, TargetRev5);
		TestTrue(TEXT("Multiline message preserved"), SearchRes.Commits[0].FullMessage.Contains(TEXT("Third line")));
	}

	// 5. Tag history without checking out tag; branch, index, and working files stay untouched
	Repo.WriteFile(TEXT("staged_keep.txt"), TEXT("keep staged\n"));
	Repo.RunGit(TEXT("add staged_keep.txt"));
	Repo.WriteFile(TEXT("dirty_keep.txt"), TEXT("dirty working copy\n"));

	FString BranchBefore;
	Repo.RunGit(TEXT("rev-parse --abbrev-ref HEAD"), &BranchBefore);

	FVcsRepoHistoryQuery TagQuery;
	TagQuery.RefName = TEXT("v1.0.0");
	TagQuery.MaxCount = 50;
	FVcsRepoHistoryPage TagPage = Repo.Provider.GetRepositoryHistory(TagQuery);
	TestTrue(TEXT("Tag history query succeeded"), TagPage.bSuccess);
	TestEqual(TEXT("Tag v1.0.0 has exactly 10 commits"), TagPage.Commits.Num(), 10);

	FString BranchAfter;
	Repo.RunGit(TEXT("rev-parse --abbrev-ref HEAD"), &BranchAfter);
	TestEqual(TEXT("Current branch unchanged after viewing tag history"), BranchAfter.TrimStartAndEnd(), BranchBefore.TrimStartAndEnd());

	FString StagedAfter;
	Repo.RunGit(TEXT("diff --cached --name-only"), &StagedAfter);
	TestEqual(TEXT("Index unchanged after viewing tag history"), StagedAfter.TrimStartAndEnd(), FString(TEXT("staged_keep.txt")));
	TestTrue(TEXT("Working file dirty_keep.txt untouched"), FPaths::FileExists(FPaths::Combine(Repo.RepoDir, TEXT("dirty_keep.txt"))));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGitCommitDetailsEdgeCasesTest,
	"UE_VCS_Pro.Git.RepoHistory.FirstMergeRenameDeleteAndRefs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FGitCommitDetailsEdgeCasesTest::RunTest(const FString& Parameters)
{
	RepoHistoryTestHelpers::FDisposableHistoryRepo Repo;
	TestTrue(TEXT("Repo initialized"), Repo.InitEmpty());

	// 1. First (root) commit
	Repo.WriteFile(TEXT("root.txt"), TEXT("root line 1\n"));
	Repo.RunGit(TEXT("add root.txt"));
	Repo.RunGit(TEXT("commit -m \"Root commit\""));
	FString RootSha;
	Repo.RunGit(TEXT("rev-parse HEAD"), &RootSha);
	RootSha.TrimStartAndEndInline();

	FVcsCommitDetails RootDetails;
	TestTrue(TEXT("GetCommitDetails for root commit"), Repo.Provider.GetCommitDetails(RootSha, RootDetails));
	TestEqual(TEXT("Root commit has 0 parents"), RootDetails.ParentIds.Num(), 0);
	TestEqual(TEXT("Root commit has 1 added file"), RootDetails.ChangedFiles.Num(), 1);
	if (RootDetails.ChangedFiles.Num() == 1)
	{
		TestEqual(TEXT("Root file status is Added"), RootDetails.ChangedFiles[0].Status, EVcsFileStatus::Added);
	}
	FVcsDiffResult RootDiff = Repo.Provider.GetFileDiffInRevision(RootSha, TEXT("root.txt"));
	TestTrue(TEXT("Root commit file diff succeeded"), RootDiff.bSuccess && RootDiff.DiffLines.Num() > 0);

	// 2. Rename & delete commit
	Repo.RunGit(TEXT("mv root.txt renamed_root.txt"));
	Repo.WriteFile(TEXT("to_delete.txt"), TEXT("bye\n"));
	Repo.RunGit(TEXT("add to_delete.txt"));
	Repo.RunGit(TEXT("commit -m \"Add to_delete and rename\""));

	Repo.RunGit(TEXT("rm to_delete.txt"));
	Repo.RunGit(TEXT("commit -m \"Delete to_delete\""));
	FString DeleteSha;
	Repo.RunGit(TEXT("rev-parse HEAD"), &DeleteSha);
	DeleteSha.TrimStartAndEndInline();

	FVcsCommitDetails DeleteDetails;
	TestTrue(TEXT("GetCommitDetails for delete commit"), Repo.Provider.GetCommitDetails(DeleteSha, DeleteDetails));
	TestEqual(TEXT("Delete commit has 1 file"), DeleteDetails.ChangedFiles.Num(), 1);
	if (DeleteDetails.ChangedFiles.Num() == 1)
	{
		TestEqual(TEXT("Deleted file status is Deleted"), DeleteDetails.ChangedFiles[0].Status, EVcsFileStatus::Deleted);
	}
	FVcsDiffResult DelDiff = Repo.Provider.GetFileDiffInRevision(DeleteSha, TEXT("to_delete.txt"));
	TestTrue(TEXT("Deleted file diff succeeded"), DelDiff.bSuccess && DelDiff.DiffLines.Num() > 0);

	// 3. Merge commit (2 parents)
	FString MainBranch;
	Repo.RunGit(TEXT("rev-parse --abbrev-ref HEAD"), &MainBranch);
	MainBranch.TrimStartAndEndInline();

	Repo.RunGit(TEXT("checkout -b feature/merge-test"));
	Repo.WriteFile(TEXT("feature.txt"), TEXT("feature work\n"));
	Repo.RunGit(TEXT("add feature.txt"));
	Repo.RunGit(TEXT("commit -m \"Feature commit\""));

	Repo.RunGit(FString::Printf(TEXT("checkout \"%s\""), *MainBranch));
	Repo.WriteFile(TEXT("main_other.txt"), TEXT("main work\n"));
	Repo.RunGit(TEXT("add main_other.txt"));
	Repo.RunGit(TEXT("commit -m \"Main commit\""));
	Repo.RunGit(TEXT("merge --no-ff feature/merge-test -m \"Merge feature branch\""));

	FString MergeSha;
	Repo.RunGit(TEXT("rev-parse HEAD"), &MergeSha);
	MergeSha.TrimStartAndEndInline();

	FVcsCommitDetails MergeDetails;
	TestTrue(TEXT("GetCommitDetails for merge commit"), Repo.Provider.GetCommitDetails(MergeSha, MergeDetails));
	TestEqual(TEXT("Merge commit has 2 parents"), MergeDetails.ParentIds.Num(), 2);
	TestTrue(TEXT("Merge commit lists changed files"), MergeDetails.ChangedFiles.Num() >= 1);

	// 4. GetRefs lists local branches and tags
	Repo.RunGit(TEXT("tag v2.0.0"));
	FVcsRefListResult Refs = Repo.Provider.GetRefs();
	TestTrue(TEXT("GetRefs succeeded"), Refs.bSuccess);
	TestFalse(TEXT("Not detached HEAD"), Refs.bIsDetachedHead);
	bool bFoundTag = false;
	bool bFoundCurrent = false;
	for (const FVcsRefEntry& R : Refs.Refs)
	{
		if (R.RefType == EVcsRefType::Tag && R.Name == TEXT("v2.0.0")) bFoundTag = true;
		if (R.bIsCurrentBranch && R.Name == MainBranch) bFoundCurrent = true;
	}
	TestTrue(TEXT("Tag v2.0.0 listed"), bFoundTag);
	TestTrue(TEXT("Current branch highlighted"), bFoundCurrent);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
