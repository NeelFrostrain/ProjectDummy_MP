// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IVcsProvider.h"

/**
 * Plastic SCM / Unity VCS provider implementation for Unreal Engine.
 * Supports Plastic workspaces, branches, checkin, unco, and memory logging.
 */
class UE_VCS_PRO_API FPlasticVcsProvider : public IVcsProvider
{
public:
	FPlasticVcsProvider();
	virtual ~FPlasticVcsProvider() override = default;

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
	virtual bool Shelve(const TArray<FString>& InFiles, const FString& InDescription, FString& OutError) override;
	virtual bool Unshelve(const FString& InShelveIdOrName, FString& OutError) override;
	virtual FVcsProviderCapabilities GetCapabilities() const override;
	//~ End IVcsProvider Interface

	bool RunCmCommand(const FString& Arguments, FString& OutStdOut, FString& OutStdErr, int32& OutReturnCode, int32 TimeoutSeconds = 60) const;

private:
	FString CmExecutablePath;
	FString CurrentBranch;
	bool bIsInitialized = false;
};
