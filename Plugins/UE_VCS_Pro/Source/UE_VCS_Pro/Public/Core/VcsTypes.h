// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"
#include "Math/Color.h"
#include "Internationalization/Text.h"
#include "VcsTypes.generated.h"


/**
 * Backend VCS types supported by UE-VCS-Pro
 */
UENUM(BlueprintType)
enum class EVcsBackendType : uint8
{
	None,
	Git,
	Perforce,
	Plastic,
	SVN
};

/**
 * File status states in version control
 */
UENUM(BlueprintType)
enum class EVcsFileStatus : uint8
{
	Unknown,
	Unmodified,
	Added,
	Modified,
	Deleted,
	Renamed,
	Conflicted,
	LockedByOther,
	Untracked,
	Ignored
};

/**
 * Grouping modes for the changelist tree view
 */
UENUM(BlueprintType)
enum class EVcsGroupingMode : uint8
{
	Folder UMETA(DisplayName = "Folder"),
	AssetType UMETA(DisplayName = "Asset Type"),
	Status UMETA(DisplayName = "Status"),
	DependencyChain UMETA(DisplayName = "Dependency Chain"),
	Flat UMETA(DisplayName = "Flat List")
};

/**
 * Represents the state of a single file in the VCS working copy
 */
USTRUCT(BlueprintType)
struct UE_VCS_PRO_API FVcsFileState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString LocalFilePath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString RelativeFilePath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString OldRelativeFilePath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString AssetPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FName AssetClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	EVcsFileStatus Status = EVcsFileStatus::Unknown;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString LockOwner;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	bool bIsStaged = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	bool bHasStagedChanges = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	bool bHasUnstagedChanges = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	bool bIsSelected = true;

	bool IsPartiallyStaged() const
	{
		return bHasStagedChanges && bHasUnstagedChanges;
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	bool bIsLocked = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	int64 FileSize = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FDateTime ModificationTime = FDateTime::MinValue();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString ExtraInfo;

	FString GetFileName() const
	{
		return FPaths::GetCleanFilename(LocalFilePath.IsEmpty() ? RelativeFilePath : LocalFilePath);
	}

	FString GetDirectoryPath() const
	{
		return FPaths::GetPath(RelativeFilePath.IsEmpty() ? LocalFilePath : RelativeFilePath);
	}

	FText GetStatusText() const
	{
		switch (Status)
		{
		case EVcsFileStatus::Added:         return NSLOCTEXT("UEVCSPro", "StatusAdded", "Added");
		case EVcsFileStatus::Modified:      return NSLOCTEXT("UEVCSPro", "StatusModified", "Modified");
		case EVcsFileStatus::Deleted:       return NSLOCTEXT("UEVCSPro", "StatusDeleted", "Deleted");
		case EVcsFileStatus::Renamed:       return NSLOCTEXT("UEVCSPro", "StatusRenamed", "Renamed");
		case EVcsFileStatus::Conflicted:    return NSLOCTEXT("UEVCSPro", "StatusConflicted", "Conflicted");
		case EVcsFileStatus::LockedByOther: return NSLOCTEXT("UEVCSPro", "StatusLocked", "Locked");
		case EVcsFileStatus::Untracked:     return NSLOCTEXT("UEVCSPro", "StatusUntracked", "Untracked");
		case EVcsFileStatus::Ignored:       return NSLOCTEXT("UEVCSPro", "StatusIgnored", "Ignored");
		case EVcsFileStatus::Unmodified:    return NSLOCTEXT("UEVCSPro", "StatusUnmodified", "Unmodified");
		default:                            return NSLOCTEXT("UEVCSPro", "StatusUnknown", "Unknown");
		}
	}

	FLinearColor GetStatusColor() const
	{
		switch (Status)
		{
		case EVcsFileStatus::Added:         return FLinearColor(0.2f, 0.8f, 0.3f, 1.0f); // Green
		case EVcsFileStatus::Modified:      return FLinearColor(0.2f, 0.6f, 1.0f, 1.0f); // Blue
		case EVcsFileStatus::Deleted:       return FLinearColor(0.9f, 0.3f, 0.3f, 1.0f); // Red
		case EVcsFileStatus::Renamed:       return FLinearColor(0.9f, 0.6f, 0.2f, 1.0f); // Orange
		case EVcsFileStatus::Conflicted:    return FLinearColor(1.0f, 0.1f, 0.1f, 1.0f); // Bright Red
		case EVcsFileStatus::LockedByOther: return FLinearColor(0.8f, 0.4f, 0.8f, 1.0f); // Purple
		case EVcsFileStatus::Untracked:     return FLinearColor(0.6f, 0.6f, 0.6f, 1.0f); // Grey
		default:                            return FLinearColor(0.5f, 0.5f, 0.5f, 1.0f);
		}
	}
};

/**
 * Line diff entry for text-based changes
 */
UENUM(BlueprintType)
enum class EVcsDiffLineType : uint8
{
	Unchanged,
	Added,
	Removed,
	Header
};

USTRUCT(BlueprintType)
struct UE_VCS_PRO_API FVcsDiffLine
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	EVcsDiffLineType LineType = EVcsDiffLineType::Unchanged;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	int32 OldLineNumber = -1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	int32 NewLineNumber = -1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString Content;
};

/**
 * Diff inspection result for assets and files
 */
USTRUCT(BlueprintType)
struct UE_VCS_PRO_API FVcsDiffResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	bool bSuccess = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	bool bIsBinary = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString FilePath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString RawDiffText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	TArray<FVcsDiffLine> DiffLines;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	TArray<FString> PropertyChanges;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString ErrorMessage;
};

/**
 * A single history / revision entry
 */
USTRUCT(BlueprintType)
struct UE_VCS_PRO_API FVcsHistoryEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString RevisionId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString ShortRevisionId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString Author;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FDateTime Date = FDateTime::MinValue();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString Message;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	TArray<FString> ChangedFiles;
};

/**
 * High-level repository status summary
 */
USTRUCT(BlueprintType)
struct UE_VCS_PRO_API FVcsStatus
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	EVcsBackendType BackendType = EVcsBackendType::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString BackendName = TEXT("None");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString CurrentBranch = TEXT("Unknown");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	int32 CommitsAhead = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	int32 CommitsBehind = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	bool bHasConflicts = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString RepoRoot;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString ServerUrl;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString UserName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	bool bIsAvailable = false;
};


/**
 * Structured session record for logging to memory.md
 */
USTRUCT(BlueprintType)
struct UE_VCS_PRO_API FVcsSessionLogEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FDateTime Timestamp = FDateTime::Now();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString BackendName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString BranchOrChangelist;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString Action; // e.g. "Submit", "Revert", "Sync", "Shelve", "Conflict Resolved"

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	TArray<FString> Files;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString Description;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	TArray<FString> RelatedAssets;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString Conflicts = TEXT("none");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString Result = TEXT("Success");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString Notes;
};

/**
 * Record representing a shelved / stashed changelist
 */
USTRUCT(BlueprintType)
struct UE_VCS_PRO_API FVcsShelveEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString Id;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FDateTime Date = FDateTime::MinValue();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString Description;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString BranchName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	TArray<FString> Files;
};

/**
 * Result of the pre-commit quality gate / sanitizer check
 */
USTRUCT(BlueprintType)
struct UE_VCS_PRO_API FVcsSanitizerResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	bool bCanProceed = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	TArray<FString> CompileErrors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	TArray<FString> CompileWarnings;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	TArray<FString> FixedRedirectors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	TArray<FString> LargeUnLfsFiles;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	TArray<FString> MissingDependencies;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VCS")
	FString SummaryMessage;
};

/**
 * Classification preview before reverting tracked changes or removing untracked files
 */
struct UE_VCS_PRO_API FVcsRevertPreview
{
	bool bClassificationSucceeded = false;
	TArray<FString> TrackedFiles;
	TArray<FString> UntrackedFiles;
	TArray<FString> UnclassifiedFiles;
	FString ErrorMessage;
};

/**
 * Detailed outcome of a revert / untracked-removal operation
 */
struct UE_VCS_PRO_API FVcsRevertResult
{
	bool bSuccess = false;
	bool bStateMayBePartiallyModified = false;
	TArray<FString> RevertedTrackedFiles;
	TArray<FString> RemovedUntrackedFiles;
	TArray<FString> BackedUpUntrackedFiles;
	FString BackupDirectory;
	TMap<FString, FString> PerFileErrors;
	FString SummaryError;
};

/**
 * Explicit backend capability flags so UI never overstates unsupported features
 */
struct UE_VCS_PRO_API FVcsProviderCapabilities
{
	bool bSupportsBranches = false;
	bool bSupportsBranchManagement = false;
	bool bSupportsShelving = false;
	bool bSupportsShelfBrowsing = false;
	bool bSupportsLocking = false;
	bool bSupportsRevisionDump = false;
	bool bSupportsPush = false;
	bool bSupportsSafeSync = false;
	bool bSupportsNamedChangelists = false;
	bool bSupportsWorldPartitionReview = true;
	bool bSupportsRepoHistory = false;
	bool bSupportsTags = false;
};

enum class EVcsSyncPolicy : uint8
{
	Merge,
	Rebase
};

struct UE_VCS_PRO_API FVcsSyncPreview
{
	bool bSuccess = false;
	bool bHasIncomingChanges = false;
	bool bSyncInProgress = false;
	FString ActiveSyncState; // e.g. "Merge in progress", "Rebase in progress"
	TArray<FString> IncomingCommits;
	TArray<FString> IncomingFiles;
	TArray<FString> DirtyPackages;
	FString ErrorMessage;
};

struct UE_VCS_PRO_API FVcsSyncResult
{
	bool bSuccess = false;
	bool bHasConflicts = false;
	TArray<FString> ConflictedFiles;
	FString Message;
};

struct UE_VCS_PRO_API FVcsNamedChangelist
{
	FString Id;
	FString Description;
	TArray<FString> Files;
};

struct UE_VCS_PRO_API FVcsWorldPartitionActorDiff
{
	FString ActorGuid;
	FString ActorLabel;
	FString ActorClass;
	FString MapName;
	FString PackagePath;
	EVcsFileStatus ChangeType = EVcsFileStatus::Modified;
	FString Details;
};

struct UE_VCS_PRO_API FVcsWorldPartitionReviewResult
{
	bool bSuccess = false;
	FString MapName;
	TArray<FVcsWorldPartitionActorDiff> ActorDiffs;
	TArray<FString> MissingCompanionPackages;
	FString Summary;
};

struct UE_VCS_PRO_API FVcsRepoHistoryQuery
{
	FString RefName;
	FString SearchQuery;
	int32 Skip = 0;
	int32 MaxCount = 50;
};

struct UE_VCS_PRO_API FVcsCommitChangedFile
{
	FString RelativeFilePath;
	FString OldRelativeFilePath;
	EVcsFileStatus Status = EVcsFileStatus::Modified;
};

struct UE_VCS_PRO_API FVcsCommitDetails
{
	bool bSuccess = false;
	FString RevisionId;
	FString ShortRevisionId;
	FString Author;
	FString AuthorEmail;
	FDateTime Date = FDateTime::MinValue();
	FString Subject;
	FString FullMessage;
	TArray<FString> ParentIds;
	TArray<FString> RefLabels;
	TArray<FVcsCommitChangedFile> ChangedFiles;
	FString ErrorMessage;
};

struct UE_VCS_PRO_API FVcsRepoHistoryPage
{
	bool bSuccess = false;
	bool bHasMore = false;
	bool bIsEmptyRepo = false;
	FString ErrorMessage;
	TArray<FVcsCommitDetails> Commits;
};

enum class EVcsRefType : uint8
{
	LocalBranch,
	RemoteBranch,
	Tag
};

struct UE_VCS_PRO_API FVcsRefEntry
{
	FString Name;
	EVcsRefType RefType = EVcsRefType::LocalBranch;
	FString ShortCommitId;
	FString Subject;
	FDateTime Date = FDateTime::MinValue();
	bool bIsCurrentBranch = false;
	bool bHasUpstream = false;
	FString UpstreamName;
	int32 CommitsAhead = 0;
	int32 CommitsBehind = 0;
};

struct UE_VCS_PRO_API FVcsRefListResult
{
	bool bSuccess = false;
	bool bIsDetachedHead = false;
	FString CurrentBranch;
	FString HeadCommitId;
	TArray<FVcsRefEntry> Refs;
	FString ErrorMessage;
};
