// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IVcsProvider.h"

/**
 * Perforce (Helix Core) version control provider implementation for Unreal Engine.
 * Supports P4 client workspaces, opened changelists, file locking/unlocking, and memory logging.
 */
class UE_VCS_PRO_API FPerforceVcsProvider : public IVcsProvider
{
public:
	FPerforceVcsProvider();
	virtual ~FPerforceVcsProvider() override = default;

	//~ Begin IVcsProvider Interface
	virtual FName GetProviderName() const override;
	virtual EVcsBackendType GetBackendType() const override;
	virtual bool IsAvailable() const override;
	virtual bool Initialize() override;
	virtual FVcsStatus GetStatus() override;
	virtual TArray<FVcsFileState> GetPendingChanges() override;
	virtual FVcsDiffResult GetDiff(const FString& InFilePath) override;
	virtual bool Submit(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError, FString& OutCommitId) override;
	virtual bool Revert(const TArray<FString>& InFiles, FString& OutError) override;
	virtual TArray<FVcsHistoryEntry> GetHistory(const FString& InFilePath, int32 MaxCount = 50) override;
	virtual bool Sync(FString& OutMessage) override;
	virtual bool Lock(const TArray<FString>& InFiles, FString& OutError) override;
	virtual bool Unlock(const TArray<FString>& InFiles, FString& OutError) override;
	virtual bool Shelve(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError) override;
	virtual bool Unshelve(const FString& InShelveIdOrName, FString& OutError) override;
	virtual bool DumpRevisionToFile(const FString& InFilePath, const FString& InRevision, const FString& OutTempFilePath, FString& OutError) override;
	virtual TArray<FVcsShelveEntry> GetShelvedChanges() override;
	virtual TArray<FString> GetShelveFiles(const FString& InShelveId) override;
	virtual bool DropShelve(const FString& InShelveId, FString& OutError) override;
	virtual bool ApplyShelve(const FString& InShelveId, FString& OutError) override;
	virtual TMap<FString, FString> GetLockedFiles() override;
	virtual FVcsProviderCapabilities GetCapabilities() const override;
	virtual TArray<FVcsNamedChangelist> GetNamedChangelists() override;
	virtual bool CreateNamedChangelist(const FString& InDescription, FString& OutChangelistId, FString& OutError) override;
	virtual bool MoveFilesToChangelist(const TArray<FString>& InFiles, const FString& InChangelistId, FString& OutError) override;
	virtual bool SubmitNamedChangelist(const FString& InChangelistId, FString& OutError, FString& OutCommitId) override;
	//~ End IVcsProvider Interface

	bool RunP4Command(const FString& Arguments, FString& OutStdOut, FString& OutStdErr, int32& OutReturnCode, int32 TimeoutSeconds = 60) const;

private:
	FString P4ExecutablePath;
	FString P4Port;
	FString P4Client;
	FString P4User;
	FString CachedMappingClient;
	TMap<FString, FString> DepotToClientPathCache;
	bool bIsInitialized = false;

	EVcsFileStatus ParseP4Action(const FString& Action) const;
	void BatchResolveDepotPaths(const TArray<FString>& DepotPaths, TMap<FString, FString>& OutDepotToClient);
};
