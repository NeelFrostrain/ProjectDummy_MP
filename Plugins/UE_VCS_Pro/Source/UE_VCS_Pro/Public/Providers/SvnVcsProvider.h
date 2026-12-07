// Copyright CyronicStudio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IVcsProvider.h"

/**
 * Apache Subversion (SVN) version control provider implementation for Unreal Engine.
 */
class UE_VCS_PRO_API FSvnVcsProvider : public IVcsProvider
{
public:
	FSvnVcsProvider();
	virtual ~FSvnVcsProvider() override = default;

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

	bool RunSvnCommand(const FString& Arguments, FString& OutStdOut, FString& OutStdErr, int32& OutReturnCode, int32 TimeoutSeconds = 60) const;

private:
	FString SvnExecutablePath;
	FString RepositoryUrl;
	FString CurrentRevision;
	bool bIsInitialized = false;
};
