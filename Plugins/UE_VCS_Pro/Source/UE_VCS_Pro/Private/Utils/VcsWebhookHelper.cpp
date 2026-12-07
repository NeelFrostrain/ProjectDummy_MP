// Copyright CyronicStudio. All Rights Reserved.

#include "Utils/VcsWebhookHelper.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"

void FVcsWebhookHelper::SendUnlockRequestNotification(
	const FString& WebhookUrl,
	const FString& AssetPath,
	const FString& LockedBy,
	const FString& RequestedBy,
	TFunction<void(bool bSuccess)> OnComplete)
{
	if (WebhookUrl.IsEmpty())
	{
		if (OnComplete) OnComplete(false);
		return;
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(WebhookUrl);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));

	FString MessageText = FString::Printf(
		TEXT("📢 *UE-VCS-Pro Unlock Request*\n*User:* %s\n*Asset:* `%s`\n*Currently Locked By:* %s\nPlease submit or unlock when ready!"),
		*RequestedBy,
		*AssetPath,
		*LockedBy
	);

	TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
	JsonObject->SetStringField(TEXT("text"), MessageText);
	JsonObject->SetStringField(TEXT("content"), MessageText); // Discord payload compatibility

	FString PayloadString;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&PayloadString);
	FJsonSerializer::Serialize(JsonObject.ToSharedRef(), Writer);

	Request->SetContentAsString(PayloadString);

	Request->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr HttpRequest, FHttpResponsePtr HttpResponse, bool bSucceeded)
	{
		bool bOk = bSucceeded && HttpResponse.IsValid() && (HttpResponse->GetResponseCode() >= 200 && HttpResponse->GetResponseCode() < 300);
		if (OnComplete)
		{
			OnComplete(bOk);
		}
	});

	Request->ProcessRequest();
}

FString FVcsWebhookHelper::ResolveTicketUrl(const FString& TicketId, const FString& UrlTemplate)
{
	if (UrlTemplate.IsEmpty() || TicketId.IsEmpty())
	{
		return FString();
	}

	FString Formatted = UrlTemplate;
	Formatted.ReplaceInline(TEXT("{id}"), *TicketId);
	Formatted.ReplaceInline(TEXT("{ticket}"), *TicketId);
	return Formatted;
}
