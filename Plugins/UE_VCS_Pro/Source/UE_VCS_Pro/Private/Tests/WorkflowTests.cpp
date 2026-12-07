// Copyright CyronicStudio. All Rights Reserved.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "HAL/FileManager.h"
#include "Diff/VcsAssetDiffEngine.h"
#include "Providers/GitVcsProvider.h"
#include "Providers/PerforceVcsProvider.h"
#include "Providers/PlasticVcsProvider.h"
#include "Providers/SvnVcsProvider.h"
#include "Utils/VcsProcessHelper.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWorldPartitionOfpaReviewTest,
	"UE_VCS_Pro.Workflows.WorldPartitionOfpaReview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FWorldPartitionOfpaReviewTest::RunTest(const FString& Parameters)
{
	FString MapName, ActorId;
	bool bIsExtObj = false;

	TestTrue(
		TEXT("Parses __ExternalActors__ path"),
		FVcsAssetDiffEngine::TryParseExternalActorPath(
			TEXT("/Game/Maps/__ExternalActors__/OpenWorld/A/BC/1234567890ABCDEF"),
			MapName, ActorId, bIsExtObj
		)
	);
	TestEqual(TEXT("MapName extracted"), MapName, FString(TEXT("OpenWorld")));
	TestEqual(TEXT("ActorId extracted"), ActorId, FString(TEXT("1234567890ABCDEF")));
	TestFalse(TEXT("Is not ExternalObject"), bIsExtObj);

	TestTrue(
		TEXT("Parses __ExternalObjects__ path"),
		FVcsAssetDiffEngine::TryParseExternalActorPath(
			TEXT("Content/__ExternalObjects__/OpenWorld/1/23/HLODLayer_01.uasset"),
			MapName, ActorId, bIsExtObj
		)
	);
	TestTrue(TEXT("Is ExternalObject"), bIsExtObj);

	// Test ReviewWorldPartitionChanges + missing companion detection
	TArray<FVcsFileState> Pending;
	{
		FVcsFileState MapState;
		MapState.RelativeFilePath = TEXT("Content/Maps/OpenWorld.umap");
		MapState.AssetPath = TEXT("/Game/Maps/OpenWorld");
		MapState.Status = EVcsFileStatus::Modified;
		Pending.Add(MapState);

		FVcsFileState ActorAdded;
		ActorAdded.RelativeFilePath = TEXT("Content/__ExternalActors__/OpenWorld/A/BC/ActorA.uasset");
		ActorAdded.AssetPath = TEXT("/Game/__ExternalActors__/OpenWorld/A/BC/ActorA");
		ActorAdded.Status = EVcsFileStatus::Added;
		Pending.Add(ActorAdded);

		FVcsFileState ActorDeleted;
		ActorDeleted.RelativeFilePath = TEXT("Content/__ExternalActors__/OpenWorld/D/EF/ActorB.uasset");
		ActorDeleted.AssetPath = TEXT("/Game/__ExternalActors__/OpenWorld/D/EF/ActorB");
		ActorDeleted.Status = EVcsFileStatus::Deleted;
		Pending.Add(ActorDeleted);
	}

	// Select only OpenWorld.umap (leaving ActorA and ActorB unselected!)
	TArray<FVcsFileState> SelectedOnlyMap = { Pending[0] };
	FVcsWorldPartitionReviewResult Review = FVcsAssetDiffEngine::ReviewWorldPartitionChanges(Pending, &SelectedOnlyMap);

	TestTrue(TEXT("Review succeeded"), Review.bSuccess);
	TestEqual(TEXT("2 OFPA actors reviewed"), Review.ActorDiffs.Num(), 2);
	TestEqual(TEXT("2 missing companion warnings detected"), Review.MissingCompanionPackages.Num(), 2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGitSafeSyncAndConflictAbortTest,
	"UE_VCS_Pro.Workflows.GitSafeSyncAndConflictAbort",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FGitSafeSyncAndConflictAbortTest::RunTest(const FString& Parameters)
{
	const FString RootDir = FPaths::Combine(
		FPaths::ProjectSavedDir(),
		TEXT("UEVCSPro"),
		TEXT("SyncTestRepos"),
		FGuid::NewGuid().ToString(EGuidFormats::Digits)
	);
	IFileManager::Get().MakeDirectory(*RootDir, true);

	const FString RemoteDir = FPaths::Combine(RootDir, TEXT("remote.git"));
	const FString LocalADir = FPaths::Combine(RootDir, TEXT("localA"));
	const FString LocalBDir = FPaths::Combine(RootDir, TEXT("localB"));
	const FString GitExe = FVcsProcessHelper::FindExecutable(TEXT("git"));

	auto RunIn = [&GitExe](const FString& Dir, const FString& Args) -> bool
	{
		FString Out, Err;
		int32 Rc = 0;
		return FVcsProcessHelper::RunProcess(GitExe, Args, Dir, Out, Err, Rc, 20) && Rc == 0;
	};

	IFileManager::Get().MakeDirectory(*RemoteDir, true);
	TestTrue(TEXT("Bare remote init"), RunIn(RemoteDir, TEXT("init --bare")));
	TestTrue(TEXT("Clone localA"), RunIn(RootDir, FString::Printf(TEXT("clone \"%s\" \"%s\""), *RemoteDir, *LocalADir)));
	RunIn(LocalADir, TEXT("config user.name \"User A\""));
	RunIn(LocalADir, TEXT("config user.email \"a@test.local\""));
	FFileHelper::SaveStringToFile(TEXT("line1\n"), *FPaths::Combine(LocalADir, TEXT("shared.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	RunIn(LocalADir, TEXT("add shared.txt"));
	RunIn(LocalADir, TEXT("commit -m \"Initial\""));
	TestTrue(TEXT("Push initial"), RunIn(LocalADir, TEXT("push -u origin HEAD")));

	TestTrue(TEXT("Clone localB"), RunIn(RootDir, FString::Printf(TEXT("clone \"%s\" \"%s\""), *RemoteDir, *LocalBDir)));
	RunIn(LocalBDir, TEXT("config user.name \"User B\""));
	RunIn(LocalBDir, TEXT("config user.email \"b@test.local\""));

	// User B pushes an update
	FFileHelper::SaveStringToFile(TEXT("from B\n"), *FPaths::Combine(LocalBDir, TEXT("remote_update.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	RunIn(LocalBDir, TEXT("add remote_update.txt"));
	RunIn(LocalBDir, TEXT("commit -m \"Update from B\""));
	TestTrue(TEXT("Push from B"), RunIn(LocalBDir, TEXT("push")));

	// User A previews sync and rebases cleanly
	FGitVcsProvider ProviderA;
	TestTrue(TEXT("ProviderA init"), ProviderA.InitializeForDirectory(LocalADir));

	FVcsSyncPreview Preview;
	TestTrue(TEXT("PreviewSync succeeded"), ProviderA.PreviewSync(Preview));
	TestTrue(TEXT("Incoming changes detected"), Preview.bHasIncomingChanges);
	TestTrue(TEXT("Incoming file listed"), Preview.IncomingFiles.Contains(TEXT("remote_update.txt")));

	FVcsSyncResult SyncRes;
	TestTrue(TEXT("SafeSync rebase succeeded"), ProviderA.SafeSync(EVcsSyncPolicy::Rebase, SyncRes));
	TestTrue(TEXT("remote_update.txt exists in localA"), FPaths::FileExists(FPaths::Combine(LocalADir, TEXT("remote_update.txt"))));

	// Create a conflict on shared.txt and test Merge conflict + AbortSync
	FFileHelper::SaveStringToFile(TEXT("B change\n"), *FPaths::Combine(LocalBDir, TEXT("shared.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	RunIn(LocalBDir, TEXT("add shared.txt"));
	RunIn(LocalBDir, TEXT("commit -m \"B modifies shared\""));
	TestTrue(TEXT("Push conflict commit from B"), RunIn(LocalBDir, TEXT("push")));

	FFileHelper::SaveStringToFile(TEXT("A change\n"), *FPaths::Combine(LocalADir, TEXT("shared.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	RunIn(LocalADir, TEXT("add shared.txt"));
	RunIn(LocalADir, TEXT("commit -m \"A modifies shared\""));

	FVcsSyncResult ConflictRes;
	TestFalse(TEXT("SafeSync merge reports conflict"), ProviderA.SafeSync(EVcsSyncPolicy::Merge, ConflictRes));
	TestTrue(TEXT("bHasConflicts is true"), ConflictRes.bHasConflicts);
	TestTrue(TEXT("shared.txt in ConflictedFiles"), ConflictRes.ConflictedFiles.Contains(TEXT("shared.txt")));

	FVcsSyncPreview InProgressPreview;
	TestTrue(TEXT("PreviewSync detects in-progress merge"), ProviderA.PreviewSync(InProgressPreview));
	TestTrue(TEXT("bSyncInProgress is true"), InProgressPreview.bSyncInProgress);

	FString AbortErr;
	TestTrue(FString::Printf(TEXT("AbortSync succeeded (err: %s)"), *AbortErr), ProviderA.AbortSync(AbortErr));

	FVcsSyncPreview AfterAbortPreview;
	TestTrue(TEXT("PreviewSync after abort"), ProviderA.PreviewSync(AfterAbortPreview));
	TestFalse(TEXT("No sync in progress after abort"), AfterAbortPreview.bSyncInProgress);

	IFileManager::Get().DeleteDirectory(*RootDir, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProviderCapabilitiesTest,
	"UE_VCS_Pro.Workflows.ProviderCapabilities",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FProviderCapabilitiesTest::RunTest(const FString& Parameters)
{
	FPerforceVcsProvider P4;
	FPlasticVcsProvider Plastic;
	FSvnVcsProvider Svn;

	FString DummyBranch;
	TestEqual(TEXT("SVN returns no synthetic branches"), Svn.GetBranches(DummyBranch).Num(), 0);
	TestFalse(TEXT("SVN does not advertise push"), Svn.GetCapabilities().bSupportsPush);
	TestFalse(TEXT("Plastic does not advertise push"), Plastic.GetCapabilities().bSupportsPush);
	TestFalse(TEXT("Uninitialized P4 does not advertise named changelists"), P4.GetCapabilities().bSupportsNamedChangelists);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
