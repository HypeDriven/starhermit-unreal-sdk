// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/StarhermitPlatform.h"

/**
 * The engine implementations of the SDK's platform seams. These are the only files that touch
 * engine subsystems (HTTP, WebSockets, Sockets, the core ticker); everything above them is engine-
 * independent and unit-tested without the editor. Keep them adapters: no protocol decisions here.
 */

STARHERMIT_API DECLARE_LOG_CATEGORY_EXTERN(LogStarhermit, Log, All);

/** HTTP over FHttpModule. Completion delegates arrive on the game thread. */
class STARHERMIT_API FStarhermitHttpModuleTransport : public IStarhermitHttpTransport
{
public:
	virtual TSharedPtr<IStarhermitHttpCall> Send(const FStarhermitHttpRequest& Request, TFunction<void(const FStarhermitHttpResponse&)> OnComplete) override;
};

/** Timers on FTSTicker's core ticker; time from FPlatformTime and FDateTime::UtcNow. */
class STARHERMIT_API FStarhermitTickerScheduler : public IStarhermitScheduler, public TSharedFromThis<FStarhermitTickerScheduler>
{
public:
	virtual ~FStarhermitTickerScheduler() override;
	virtual double NowSeconds() const override;
	virtual FDateTime UtcNow() const override;
	virtual uint64 Schedule(double DelaySeconds, TFunction<void()> Callback) override;
	virtual void CancelTimer(uint64 Handle) override;

private:
	uint64 NextHandle = 0;
	TMap<uint64, FTSTicker::FDelegateHandle> Pending;
};

/** WebSockets over the engine's WebSockets module (libwebsockets, or the browser's on HTML5). */
class STARHERMIT_API FStarhermitEngineWebSocketFactory : public IStarhermitWebSocketFactory
{
public:
	virtual TSharedRef<IStarhermitWebSocket> Create(const FString& Url, const TArray<TPair<FString, FString>>& Headers, FStarhermitWebSocketEvents Events) override;
};

/** UDP over ISocketSubsystem, polled from the core ticker, for voice protocol v2's UDP transport. */
class STARHERMIT_API FStarhermitEngineUdpSocketFactory : public IStarhermitUdpSocketFactory
{
public:
	virtual TSharedPtr<IStarhermitUdpSocket> Open(const FString& Host, int32 Port, TFunction<void(const TArray<uint8>&)> OnDatagram) override;
};

/** Routes SDK log lines (already redacted) to LogStarhermit. */
class STARHERMIT_API FStarhermitEngineLogger : public IStarhermitLogger
{
public:
	virtual void Log(EStarhermitLogLevel Level, const FString& Message) override;
};
