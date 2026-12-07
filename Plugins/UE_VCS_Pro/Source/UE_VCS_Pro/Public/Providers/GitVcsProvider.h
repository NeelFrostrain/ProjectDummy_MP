// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IVcsProvider.h"

/**
 * Git version control provider implementation for Unreal Engine.
 * Supports standard Git repos, Git LFS, staged/unstaged tracking, and memory logging.
 */
class UE_VCS_PRO_API FGitVcsProvider : public IVcsProvider
{
public:
	FGitVcsProvider();
	virtual ~FGitVcsProvider() override = default;

	//~ Begin IVcsProvider Interface
	virtual FName GetProviderName() const override;
	virtual EVcsBackendType GetBackendType() const override;
	virtual bool IsAvailable() const override;
	virtual bool Initialize() override;
	virtual FVcsStatus GetStatus() override;
	virtual TArray<FVcsFileState> GetPendingChanges() override;
	virtual bool GetRepositorySnapshot(FVcsStatus& OutStatus, TArray<FVcsFileState>& OutPendingFiles) override;
	virtual TArray<FString> GetShelveFiles(const FString& InShelveId) override;
	virtual FVcsDiffResult GetDiff(const FString& InFilePath) override;
	virtual bool Submit(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError, FString& OutCommitId) override;
	virtual bool Revert(const TArray<FString>& InFiles, FString& OutError) override;
	virtual TArray<FVcsHistoryEntry> GetHistory(const FString& InFilePath, int32 MaxCount = 50) override;
	virtual bool Sync(FString& OutMessage) override;
	virtual bool Push(FString& OutMessage) override;
	virtual bool Lock(const TArray<FString>& InFiles, FString& OutError) override;
	virtual bool Unlock(const TArray<FString>& InFiles, FString& OutError) override;
	virtual bool Shelve(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError) override;
	virtual bool Unshelve(const FString& InShelveIdOrName, FString& OutError) override;
	virtual bool DumpRevisionToFile(const FString& InFilePath, const FString& InRevision, const FString& OutTempFilePath, FString& OutError) override;
	virtual TArray<FString> GetBranches(FString& OutCurrentBranch) override;
	virtual bool SwitchBranch(const FString& InBranchName, FString& OutError) override;
	virtual bool CreateBranch(const FString& InNewBranchName, const FString& InStartPoint, FString& OutError) override;
	virtual bool DeleteBranch(const FString& InBranchName, bool bForce, FString& OutError) override;
	virtual TArray<FVcsShelveEntry> GetShelvedChanges() override;
	virtual bool DropShelve(const FString& InShelveId, FString& OutError) override;
	virtual bool ApplyShelve(const FString& InShelveId, FString& OutError) override;
	virtual TMap<FString, FString> GetLockedFiles() override;
	virtual TArray<FString> GetFilesInRevision(const FString& InRevisionId) override;
	virtual FVcsProviderCapabilities GetCapabilities() const override;
	virtual bool PreviewSync(FVcsSyncPreview& OutPreview) override;
	virtual bool SafeSync(EVcsSyncPolicy Policy, FVcsSyncResult& OutResult) override;
	virtual bool ContinueSync(FVcsSyncResult& OutResult) override;
	virtual bool AbortSync(FString& OutError) override;
	virtual FVcsRepoHistoryPage GetRepositoryHistory(const FVcsRepoHistoryQuery& Query) override;
	virtual bool GetCommitDetails(const FString& InRevisionId, FVcsCommitDetails& OutDetails) override;
	virtual FVcsDiffResult GetFileDiffInRevision(
		const FString& InRevisionId,
		const FString& InFilePath,
		const FString& InParentRevisionId = FString(),
		const FString& InOldFilePath = FString()) override;
	virtual FVcsRefListResult GetRefs() override;
	//~ End IVcsProvider Interface



	/** Initialize the provider against an explicit repository directory (useful for tests and multi-repo workflows) */
	bool InitializeForDirectory(const FString& InDirectory);

	/** Classify files into tracked vs untracked before reverting or deleting */
	bool PreviewRevert(const TArray<FString>& InFiles, FVcsRevertPreview& OutPreview) const;

	/** Revert only tracked files (restore to HEAD / unstage newly added files) */
	bool RevertTrackedFiles(const TArray<FString>& InTrackedFiles, FVcsRevertResult& OutResult);

	/** Remove only verified untracked files, optionally creating a verified recovery backup first */
	bool RemoveUntrackedFiles(const TArray<FString>& InUntrackedFiles, bool bCreateRecoveryBackup, FVcsRevertResult& OutResult);

	/** Runs a git command inside the repository root directory */
	bool RunGitCommand(
		const FString& Arguments,
		FString& OutStdOut,
		FString& OutStdErr,
		int32& OutReturnCode,
		int32 TimeoutSeconds = 60,
		const TMap<FString, FString>* EnvOverrides = nullptr,
		const TAtomic<bool>* CancelFlag = nullptr,
		bool* OutTimedOut = nullptr,
		bool* OutCancelled = nullptr
	) const;

	/** Get detected Git binary path */
	const FString& GetGitExecutablePath() const { return GitExecutablePath; }

	/** Get detected repository root directory */
	const FString& GetRepositoryRoot() const { return RepositoryRoot; }

private:
	FString GitExecutablePath;
	FString RepositoryRoot;
	FString CachedUserName;
	mutable TAtomic<bool> bExecutableChecked{ false };
	mutable TAtomic<bool> bExecutableAvailable{ false };
	bool bIsInitialized = false;

	void ParseDiffOutput(const FString& RawDiff, FVcsDiffResult& OutResult) const;
	EVcsFileStatus ParsePorcelainStatusCode(const FString& Code) const;
	FString GetRelativePathToRepo(const FString& InFilePath) const;
};
