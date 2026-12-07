// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/VcsTypes.h"

/**
 * Interface representing a Version Control System backend (Git, Perforce, Plastic, SVN, etc.)
 */
class UE_VCS_PRO_API IVcsProvider
{
public:
	virtual ~IVcsProvider() = default;

	/** Get the human-readable identifier for this provider */
	virtual FName GetProviderName() const = 0;

	/** Get the backend type enum */
	virtual EVcsBackendType GetBackendType() const = 0;

	/** Checks if this provider is installed, available on the system, and properly configured for the current project */
	virtual bool IsAvailable() const = 0;

	/** Initialize the provider context for the current project */
	virtual bool Initialize() = 0;

	/** Retrieve the current repository status (branch, ahead/behind count, server URL, etc.) */
	virtual FVcsStatus GetStatus() = 0;

	/** Retrieve all modified, added, deleted, renamed, conflicted, or untracked files */
	virtual TArray<FVcsFileState> GetPendingChanges() = 0;

	/** Retrieve status and pending changes together in a single consolidated snapshot where supported */
	virtual bool GetRepositorySnapshot(FVcsStatus& OutStatus, TArray<FVcsFileState>& OutPendingFiles)
	{
		OutStatus = GetStatus();
		OutPendingFiles = GetPendingChanges();
		return OutStatus.bIsAvailable;
	}

	/** Lazily query the files contained in a specific shelved changelist / stash */
	virtual TArray<FString> GetShelveFiles(const FString& InShelveId) { return TArray<FString>(); }

	/** Get diff information for a specific file or asset */
	virtual FVcsDiffResult GetDiff(const FString& InFilePath) = 0;

	/** Submit / commit the specified files with the given description */
	virtual bool Submit(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError, FString& OutCommitId) = 0;

	/** Revert / discard changes to the specified files */
	virtual bool Revert(const TArray<FString>& InFiles, FString& OutError) = 0;

	/** Retrieve revision history / commit log for a specific asset or repository-wide if path is empty */
	virtual TArray<FVcsHistoryEntry> GetHistory(const FString& InFilePath, int32 MaxCount = 50) = 0;

	/** Sync / pull latest changes from the remote repository */
	virtual bool Sync(FString& OutMessage) = 0;

	/** Push local commits to the remote repository (Git push, etc.) */
	virtual bool Push(FString& OutMessage) { OutMessage = TEXT("Push not applicable for this provider."); return true; }

	/** Lock files to prevent other users from modifying them (Perforce, Plastic, Git LFS locks) */
	virtual bool Lock(const TArray<FString>& InFiles, FString& OutError) { OutError = TEXT("Locking not supported by this provider"); return false; }

	/** Unlock files */
	virtual bool Unlock(const TArray<FString>& InFiles, FString& OutError) { OutError = TEXT("Unlocking not supported by this provider"); return false; }

	/** Shelve / stash the specified files with a description */
	virtual bool Shelve(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError) { OutError = TEXT("Shelving not supported by this provider"); return false; }

	/** Unshelve / pop stashed changes */
	virtual bool Unshelve(const FString& InShelveIdOrName, FString& OutError) { OutError = TEXT("Unshelving not supported by this provider"); return false; }

	/** Dump a historical revision of a file to a specified temporary path on disk */
	virtual bool DumpRevisionToFile(const FString& InFilePath, const FString& InRevision, const FString& OutTempFilePath, FString& OutError) { OutError = TEXT("Revision dumping not supported by this provider"); return false; }

	/** Query all available branches (local and remote) */
	virtual TArray<FString> GetBranches(FString& OutCurrentBranch) { OutCurrentBranch = FString(); return TArray<FString>(); }

	/** Switch / checkout a branch */
	virtual bool SwitchBranch(const FString& InBranchName, FString& OutError) { OutError = TEXT("Branch switching not supported by this provider"); return false; }

	/** Create a new branch */
	virtual bool CreateBranch(const FString& InNewBranchName, const FString& InStartPoint, FString& OutError) { OutError = TEXT("Branch creation not supported by this provider"); return false; }

	/** Delete a local branch */
	virtual bool DeleteBranch(const FString& InBranchName, bool bForce, FString& OutError) { OutError = TEXT("Branch deletion not supported by this provider"); return false; }

	/** Query list of existing shelves / stashes */
	virtual TArray<FVcsShelveEntry> GetShelvedChanges() { return TArray<FVcsShelveEntry>(); }

	/** Drop / delete a shelved changelist */
	virtual bool DropShelve(const FString& InShelveId, FString& OutError) { OutError = TEXT("Dropping shelves not supported by this provider"); return false; }

	/** Apply a shelved changelist without dropping it */
	virtual bool ApplyShelve(const FString& InShelveId, FString& OutError) { OutError = TEXT("Applying shelves not supported by this provider"); return false; }

	/** Query locked files on server (returns RelativeFilePath -> LockOwner) */
	virtual TMap<FString, FString> GetLockedFiles() { return TMap<FString, FString>(); }

	/** Query files changed in a specific historical revision (returns list of RelativeFilePath) */
	virtual TArray<FString> GetFilesInRevision(const FString& InRevisionId) { return TArray<FString>(); }

	/** Advertise exact capabilities supported by this backend and workspace */
	virtual FVcsProviderCapabilities GetCapabilities() const { return FVcsProviderCapabilities(); }

	/** Preview incoming sync changes, in-progress merge/rebase state, and dirty packages */
	virtual bool PreviewSync(FVcsSyncPreview& OutPreview)
	{
		OutPreview = FVcsSyncPreview();
		OutPreview.ErrorMessage = TEXT("Safe sync preview is not supported by this provider.");
		return false;
	}

	/** Execute sync with explicit Merge or Rebase policy */
	virtual bool SafeSync(EVcsSyncPolicy Policy, FVcsSyncResult& OutResult)
	{
		OutResult.bSuccess = Sync(OutResult.Message);
		return OutResult.bSuccess;
	}

	/** Continue an interrupted merge or rebase after resolving conflicts */
	virtual bool ContinueSync(FVcsSyncResult& OutResult)
	{
		OutResult.bSuccess = false;
		OutResult.Message = TEXT("Continue sync is not supported by this provider.");
		return false;
	}

	/** Abort an in-progress merge or rebase */
	virtual bool AbortSync(FString& OutError)
	{
		OutError = TEXT("Abort sync is not supported by this provider.");
		return false;
	}

	/** Named pending changelist operations (Perforce) */
	virtual TArray<FVcsNamedChangelist> GetNamedChangelists() { return TArray<FVcsNamedChangelist>(); }
	virtual bool CreateNamedChangelist(const FString& InDescription, FString& OutChangelistId, FString& OutError)
	{
		OutError = TEXT("Named changelists not supported by this provider.");
		return false;
	}
	virtual bool MoveFilesToChangelist(const TArray<FString>& InFiles, const FString& InChangelistId, FString& OutError)
	{
		OutError = TEXT("Named changelists not supported by this provider.");
		return false;
	}
	virtual bool SubmitNamedChangelist(const FString& InChangelistId, FString& OutError, FString& OutCommitId)
	{
		OutError = TEXT("Named changelists not supported by this provider.");
		return false;
	}

	/** Paged repository-wide commit history query */
	virtual FVcsRepoHistoryPage GetRepositoryHistory(const FVcsRepoHistoryQuery& Query)
	{
		FVcsRepoHistoryPage Page;
		Page.ErrorMessage = TEXT("Repository history is not supported by this provider.");
		return Page;
	}

	/** Detailed commit inspection (full message, parents, changed files with status) */
	virtual bool GetCommitDetails(const FString& InRevisionId, FVcsCommitDetails& OutDetails)
	{
		OutDetails = FVcsCommitDetails();
		OutDetails.ErrorMessage = TEXT("Commit detail inspection is not supported by this provider.");
		return false;
	}

	/** Diff a file in a specific historical revision against its parent (or empty tree for root commit) */
	virtual FVcsDiffResult GetFileDiffInRevision(
		const FString& InRevisionId,
		const FString& InFilePath,
		const FString& InParentRevisionId = FString(),
		const FString& InOldFilePath = FString())
	{
		FVcsDiffResult Res;
		Res.FilePath = InFilePath;
		Res.ErrorMessage = TEXT("Historical revision diffing is not supported by this provider.");
		return Res;
	}

	/** Query local branches, remote branches, and tags with upstream tracking info */
	virtual FVcsRefListResult GetRefs()
	{
		FVcsRefListResult Res;
		Res.ErrorMessage = TEXT("Ref listing is not supported by this provider.");
		return Res;
	}
};

