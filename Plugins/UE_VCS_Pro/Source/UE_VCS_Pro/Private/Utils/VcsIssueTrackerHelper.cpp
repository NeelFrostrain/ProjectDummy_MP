// Copyright CyronicStudio. All Rights Reserved.

#include "Utils/VcsIssueTrackerHelper.h"
#include "Settings/UEVCSProSettings.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"
#include "Async/Async.h"

void FVcsIssueTrackerHelper::FetchIssueAsync(const FString& IssueId, FOnIssueFetched OnComplete)
{
	FString CleanId = IssueId.TrimStartAndEnd();
	if (CleanId.IsEmpty())
	{
		OnComplete.ExecuteIfBound(false, TEXT(""), TEXT(""));
		return;
	}

	const UUEVCSProSettings* Settings = GetDefault<UUEVCSProSettings>();
	FString RequestUrl;

	if (CleanId.StartsWith(TEXT("http://")) || CleanId.StartsWith(TEXT("https://")))
	{
		RequestUrl = CleanId;
	}
	else if (Settings && !Settings->IssueTrackerUrlTemplate.IsEmpty())
	{
		RequestUrl = Settings->IssueTrackerUrlTemplate.Replace(TEXT("{id}"), *CleanId);
	}
	else
	{
		RequestUrl = FString::Printf(TEXT("https://api.github.com/repos/UnrealEngine/UnrealEngine/issues/%s"), *CleanId);
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(RequestUrl);
	Request->SetVerb(TEXT("GET"));
	Request->SetHeader(TEXT("User-Agent"), TEXT("UE-VCS-Pro-Plugin"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));

	Request->OnProcessRequestComplete().BindLambda([CleanId, OnComplete](FHttpRequestPtr Req, FHttpResponsePtr Res, bool bConnectedSuccessfully)
	{
		FString Title;
		FString FormattedSummary;

		if (bConnectedSuccessfully && Res.IsValid() && EHttpResponseCodes::IsOk(Res->GetResponseCode()))
		{
			TSharedPtr<FJsonObject> JsonObj;
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Res->GetContentAsString());

			if (FJsonSerializer::Deserialize(Reader, JsonObj) && JsonObj.IsValid())
			{
				if (JsonObj->HasField(TEXT("title")))
				{
					Title = JsonObj->GetStringField(TEXT("title"));
				}
				else if (JsonObj->HasField(TEXT("fields")))
				{
					// Jira REST format
					TSharedPtr<FJsonObject> Fields = JsonObj->GetObjectField(TEXT("fields"));
					if (Fields.IsValid() && Fields->HasField(TEXT("summary")))
					{
						Title = Fields->GetStringField(TEXT("summary"));
					}
				}
			}
		}

		if (Title.IsEmpty())
		{
			FormattedSummary = FString::Printf(TEXT("[%s] "), *CleanId);
		}
		else
		{
			FormattedSummary = FString::Printf(TEXT("[%s] %s\n\n"), *CleanId, *Title);
		}

		AsyncTask(ENamedThreads::GameThread, [OnComplete, Title, FormattedSummary]()
		{
			OnComplete.ExecuteIfBound(!Title.IsEmpty(), Title, FormattedSummary);
		});
	});

	Request->ProcessRequest();
}
