// Copyright (c) 2026 Starhermit. MIT License.
#include "Integration/StarhermitSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Integration/StarhermitEngineAdapters.h"
#include "Integration/StarhermitSettings.h"
#include "Engine/World.h"
#include "StarhermitClient.h"

namespace
{
	EStarhermitLogLevel ToLogLevel(EStarhermitSettingsLogLevel Level)
	{
		switch (Level)
		{
		case EStarhermitSettingsLogLevel::Verbose: return EStarhermitLogLevel::Verbose;
		case EStarhermitSettingsLogLevel::Info: return EStarhermitLogLevel::Info;
		case EStarhermitSettingsLogLevel::Warning: return EStarhermitLogLevel::Warning;
		case EStarhermitSettingsLogLevel::Error: return EStarhermitLogLevel::Error;
		default: return EStarhermitLogLevel::None;
		}
	}
}

void UStarhermitSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	const UStarhermitSettings* Settings = GetDefault<UStarhermitSettings>();
	CurrentOptions = MakeShared<FStarhermitOptions>();
	FStarhermitOptions& Options = *CurrentOptions;
	Options.ApiBaseUrl = Settings->ApiBaseUrl;
	Options.WebSocketBaseUrl = Settings->WebSocketBaseUrl;
	Options.GameSlug = Settings->GameSlug;
	Options.RequestTimeoutSeconds = Settings->RequestTimeoutSeconds;
	Options.ConnectTimeoutSeconds = Settings->ConnectTimeoutSeconds;
	Options.Retry.MaxAttempts = Settings->MaxAttempts;
	Options.LogLevel = ToLogLevel(Settings->LogLevel);
#if UE_BUILD_SHIPPING
	// A shipping build never talks to an endpoint without TLS, whatever the config says.
	Options.bAllowInsecureTransport = false;
#else
	Options.bAllowInsecureTransport = Settings->bAllowInsecureTransport;
#endif
	Options.Transport = MakeShared<FStarhermitHttpModuleTransport>();
	Options.Scheduler = MakeShared<FStarhermitTickerScheduler>();
	Options.WebSocketFactory = MakeShared<FStarhermitEngineWebSocketFactory>();
	Options.Logger = MakeShared<FStarhermitEngineLogger>();
	if (Settings->bEnableVoiceUdp) Options.UdpSocketFactory = MakeShared<FStarhermitEngineUdpSocketFactory>();

	Build([](FStarhermitOptions&) {});
}

void UStarhermitSubsystem::Build(TFunctionRef<void(FStarhermitOptions&)> Configure)
{
	if (Client.IsValid()) Client->Shutdown();
	Client.Reset();

	Configure(*CurrentOptions);
	FString Error;
	Client = FStarhermitClient::Create(*CurrentOptions, &Error);
	if (!Client.IsValid())
	{
		UE_LOG(LogStarhermit, Error, TEXT("Starhermit is not configured: %s"), *Error);
		return;
	}

	TWeakObjectPtr<UStarhermitSubsystem> WeakThis(this);
	Client->GetSessions().OnSessionChanged.AddLambda([WeakThis](const FStarhermitSession* Session)
	{
		if (WeakThis.IsValid()) WeakThis->OnSignedInChanged.Broadcast(Session != nullptr);
	});
	Client->GetSessions().OnSessionExpired.AddLambda([WeakThis]()
	{
		if (WeakThis.IsValid()) WeakThis->OnSessionExpired.Broadcast();
	});
	Client->Initialize();
}

void UStarhermitSubsystem::Deinitialize()
{
	if (Client.IsValid()) Client->Shutdown();
	Client.Reset();
	Super::Deinitialize();
}

UStarhermitSubsystem* UStarhermitSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UStarhermitSubsystem>() : nullptr;
}

void UStarhermitSubsystem::Reconfigure(TFunctionRef<void(FStarhermitOptions&)> Configure)
{
	Build(Configure);
}

bool UStarhermitSubsystem::IsSignedIn() const
{
	return Client.IsValid() && Client->IsSignedIn();
}

FStarhermitSessionInfo UStarhermitSubsystem::GetSessionInfo() const
{
	return Client.IsValid() ? Client->Auth().GetSessionInfo() : FStarhermitSessionInfo();
}

FString UStarhermitSubsystem::BuildOAuthAuthorizeUrl(const FString& Provider, const FString& ClientName)
{
	return Client.IsValid() ? Client->Auth().BuildAuthorizeUrl(Provider, ClientName) : FString();
}

bool UStarhermitSubsystem::CompleteOAuthRedirect(const FString& RedirectUrl, FStarhermitSessionInfo& OutSession, FStarhermitError& OutError)
{
	if (!Client.IsValid())
	{
		OutError = FStarhermitError::FeatureUnavailable(TEXT("auth.oauth"), FStarhermitFeatureReasons::AdapterNotConfigured, TEXT("Starhermit is not configured."));
		return false;
	}
	const TStarhermitResult<FStarhermitSessionInfo> Result = Client->Auth().CompleteOAuthRedirect(RedirectUrl);
	if (Result.IsError())
	{
		OutError = Result.GetError();
		return false;
	}
	OutSession = Result.GetValue();
	return true;
}

void UStarhermitSubsystem::SignOut()
{
	if (Client.IsValid()) Client->Auth().SignOut();
}
