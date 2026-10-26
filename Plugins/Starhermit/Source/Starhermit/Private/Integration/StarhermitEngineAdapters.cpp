// Copyright (c) 2026 Starhermit. MIT License.
#include "Integration/StarhermitEngineAdapters.h"

#include "HAL/PlatformTime.h"
#include "HttpModule.h"
#include "IWebSocket.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "SocketSubsystem.h"
#include "Sockets.h"
#include "WebSocketsModule.h"

DEFINE_LOG_CATEGORY(LogStarhermit);

// -----------------------------------------------------------------------------------------------
// HTTP
// -----------------------------------------------------------------------------------------------

namespace
{
	class FHttpCall : public IStarhermitHttpCall
	{
	public:
		explicit FHttpCall(TSharedRef<IHttpRequest, ESPMode::ThreadSafe> InRequest) : Request(InRequest) {}

		virtual void Cancel() override
		{
			bCancelled = true;
			Request->CancelRequest();
		}

		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request;
		bool bCancelled = false;
	};
}

TSharedPtr<IStarhermitHttpCall> FStarhermitHttpModuleTransport::Send(const FStarhermitHttpRequest& Request, TFunction<void(const FStarhermitHttpResponse&)> OnComplete)
{
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
	Http->SetVerb(Request.Method);
	Http->SetURL(Request.Url);
	for (const TPair<FString, FString>& Header : Request.Headers)
		Http->SetHeader(Header.Key, Header.Value);
	if (Request.Body.Num() > 0)
		Http->SetContent(Request.Body);
	Http->SetTimeout(static_cast<float>(Request.TimeoutSeconds));

	TSharedRef<FHttpCall> Call = MakeShared<FHttpCall>(Http);
	TWeakPtr<FHttpCall> WeakCall(Call);
	const double Started = FPlatformTime::Seconds();
	const double Timeout = Request.TimeoutSeconds;
	Http->OnProcessRequestComplete().BindLambda(
		[WeakCall, OnComplete, Started, Timeout](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnectedSuccessfully)
		{
			const TSharedPtr<FHttpCall> Pinned = WeakCall.Pin();
			if (Pinned.IsValid() && Pinned->bCancelled) return; // a cancelled call never calls back

			FStarhermitHttpResponse Out;
			if (bConnectedSuccessfully && Response.IsValid() && Response->GetResponseCode() > 0)
			{
				Out.Status = Response->GetResponseCode();
				for (const FString& Line : Response->GetAllHeaders())
				{
					FString Name, Value;
					if (Line.Split(TEXT(":"), &Name, &Value))
						Out.Headers.Emplace(Name.TrimStartAndEnd(), Value.TrimStartAndEnd());
				}
				Out.Body = Response->GetContent();
			}
			else
			{
				// The engine reports a timeout as a failed connection on most versions; the elapsed time
				// is the version-independent way to tell them apart.
				Out.Status = 0;
				Out.bTimedOut = Timeout > 0 && FPlatformTime::Seconds() - Started >= Timeout * 0.95;
				Out.TransportError = Out.bTimedOut ? TEXT("timed out") : TEXT("connection failed");
			}
			OnComplete(Out);
		});

	// The request object must outlive this function: FHttpModule keeps it alive until completion.
	Http->ProcessRequest();
	return Call;
}

// -----------------------------------------------------------------------------------------------
// Scheduler
// -----------------------------------------------------------------------------------------------

FStarhermitTickerScheduler::~FStarhermitTickerScheduler()
{
	for (const TPair<uint64, FTSTicker::FDelegateHandle>& Entry : Pending)
		FTSTicker::GetCoreTicker().RemoveTicker(Entry.Value);
}

double FStarhermitTickerScheduler::NowSeconds() const
{
	return FPlatformTime::Seconds();
}

FDateTime FStarhermitTickerScheduler::UtcNow() const
{
	return FDateTime::UtcNow();
}

uint64 FStarhermitTickerScheduler::Schedule(double DelaySeconds, TFunction<void()> Callback)
{
	const uint64 Handle = ++NextHandle;
	TWeakPtr<FStarhermitTickerScheduler> Weak(AsShared());
	const FTSTicker::FDelegateHandle Ticker = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([Weak, Handle, Callback](float) -> bool
		{
			const TSharedPtr<FStarhermitTickerScheduler> Self = Weak.Pin();
			if (Self.IsValid()) Self->Pending.Remove(Handle);
			if (Self.IsValid()) Callback();
			return false; // one shot
		}),
		static_cast<float>(FMath::Max(0.0, DelaySeconds)));
	Pending.Add(Handle, Ticker);
	return Handle;
}

void FStarhermitTickerScheduler::CancelTimer(uint64 Handle)
{
	if (const FTSTicker::FDelegateHandle* Ticker = Pending.Find(Handle))
	{
		FTSTicker::GetCoreTicker().RemoveTicker(*Ticker);
		Pending.Remove(Handle);
	}
}

// -----------------------------------------------------------------------------------------------
// WebSockets
// -----------------------------------------------------------------------------------------------

namespace
{
	class FEngineWebSocket : public IStarhermitWebSocket
	{
	public:
		FEngineWebSocket(const FString& Url, const TMap<FString, FString>& Headers, FStarhermitWebSocketEvents InEvents)
			: Events(MoveTemp(InEvents))
		{
			Socket = FWebSocketsModule::Get().CreateWebSocket(Url, FString(), Headers);
			Socket->OnConnected().AddLambda([this]() { if (Events.OnConnected) Events.OnConnected(); });
			Socket->OnConnectionError().AddLambda([this](const FString& Error) { if (Events.OnConnectionError) Events.OnConnectionError(Error); });
			Socket->OnClosed().AddLambda([this](int32 Code, const FString& Reason, bool bClean) { if (Events.OnClosed) Events.OnClosed(Code, Reason, bClean); });
			Socket->OnMessage().AddLambda([this](const FString& Text) { if (Events.OnText) Events.OnText(Text); });
			Socket->OnBinaryMessage().AddLambda([this](const void* Data, SIZE_T Size, bool bIsLastFragment)
			{
				// A binary message may arrive in fragments; the protocols are message-oriented.
				Partial.Append(static_cast<const uint8*>(Data), static_cast<int32>(Size));
				if (!bIsLastFragment) return;
				TArray<uint8> Message = MoveTemp(Partial);
				Partial.Reset();
				if (Events.OnBinary) Events.OnBinary(Message);
			});
		}

		virtual ~FEngineWebSocket() override
		{
			// Unbind first: the engine socket may outlive this adapter and must not call into it.
			Socket->OnConnected().Clear();
			Socket->OnConnectionError().Clear();
			Socket->OnClosed().Clear();
			Socket->OnMessage().Clear();
			Socket->OnBinaryMessage().Clear();
			if (Socket->IsConnected()) Socket->Close();
		}

		virtual void Connect() override { Socket->Connect(); }
		virtual void SendText(const FString& Text) override { Socket->Send(Text); }
		virtual void SendBinary(const TArray<uint8>& Bytes) override { Socket->Send(Bytes.GetData(), Bytes.Num(), true); }
		virtual void Close(int32 Code, const FString& Reason) override { Socket->Close(Code, Reason); }
		virtual bool IsConnected() const override { return Socket->IsConnected(); }

	private:
		TSharedPtr<IWebSocket> Socket;
		FStarhermitWebSocketEvents Events;
		TArray<uint8> Partial;
	};
}

TSharedRef<IStarhermitWebSocket> FStarhermitEngineWebSocketFactory::Create(const FString& Url, const TArray<TPair<FString, FString>>& Headers, FStarhermitWebSocketEvents Events)
{
	TMap<FString, FString> Upgrade;
	for (const TPair<FString, FString>& Header : Headers) Upgrade.Add(Header.Key, Header.Value);
	return MakeShared<FEngineWebSocket>(Url, Upgrade, MoveTemp(Events));
}

// -----------------------------------------------------------------------------------------------
// UDP
// -----------------------------------------------------------------------------------------------

namespace
{
	class FEngineUdpSocket : public IStarhermitUdpSocket, public TSharedFromThis<FEngineUdpSocket>
	{
	public:
		FEngineUdpSocket(ISocketSubsystem* InSubsystem, FSocket* InSocket, TSharedRef<FInternetAddr> InRemote, TFunction<void(const TArray<uint8>&)> InOnDatagram)
			: Subsystem(InSubsystem), Socket(InSocket), Remote(InRemote), OnDatagram(MoveTemp(InOnDatagram))
		{
		}

		virtual ~FEngineUdpSocket() override { Close(); }

		void StartPolling()
		{
			TWeakPtr<FEngineUdpSocket> Weak(AsShared());
			Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Weak](float) -> bool
			{
				const TSharedPtr<FEngineUdpSocket> Self = Weak.Pin();
				return Self.IsValid() && Self->Poll();
			}));
		}

		virtual void Send(const TArray<uint8>& Datagram) override
		{
			if (!Socket) return;
			int32 Sent = 0;
			Socket->SendTo(Datagram.GetData(), Datagram.Num(), Sent, *Remote);
		}

		virtual void Close() override
		{
			if (Ticker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
			Ticker.Reset();
			if (Socket)
			{
				Socket->Close();
				Subsystem->DestroySocket(Socket);
				Socket = nullptr;
			}
		}

	private:
		bool Poll()
		{
			if (!Socket) return false;
			uint32 PendingSize = 0;
			while (Socket->HasPendingData(PendingSize) && PendingSize > 0)
			{
				TArray<uint8> Buffer;
				Buffer.SetNumUninitialized(FMath::Min<uint32>(PendingSize, 2048u));
				int32 Read = 0;
				TSharedRef<FInternetAddr> From = Subsystem->CreateInternetAddr();
				if (!Socket->RecvFrom(Buffer.GetData(), Buffer.Num(), Read, *From)) break;
				// Only the relay's address is listened to; everything else is noise or an attack.
				if (!From->CompareEndpoints(*Remote)) continue;
				Buffer.SetNum(Read);
				OnDatagram(Buffer);
			}
			return true;
		}

		ISocketSubsystem* Subsystem;
		FSocket* Socket;
		TSharedRef<FInternetAddr> Remote;
		TFunction<void(const TArray<uint8>&)> OnDatagram;
		FTSTicker::FDelegateHandle Ticker;
	};
}

TSharedPtr<IStarhermitUdpSocket> FStarhermitEngineUdpSocketFactory::Open(const FString& Host, int32 Port, TFunction<void(const TArray<uint8>&)> OnDatagram)
{
	ISocketSubsystem* Subsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!Subsystem) return nullptr;

	// One lookup per voice connection; the relay host is a name the session event handed over.
	const FAddressInfoResult Resolved = Subsystem->GetAddressInfo(*Host, nullptr, EAddressInfoFlags::Default, NAME_None, ESocketType::SOCKTYPE_Datagram);
	if (Resolved.ReturnCode != SE_NO_ERROR || Resolved.Results.Num() == 0) return nullptr;
	TSharedRef<FInternetAddr> Remote = Resolved.Results[0].Address->Clone();
	Remote->SetPort(Port);

	FSocket* Socket = Subsystem->CreateSocket(NAME_DGram, TEXT("StarhermitVoiceUdp"), Remote->GetProtocolType());
	if (!Socket) return nullptr;
	Socket->SetNonBlocking(true);

	TSharedRef<FEngineUdpSocket> Udp = MakeShared<FEngineUdpSocket>(Subsystem, Socket, Remote, MoveTemp(OnDatagram));
	Udp->StartPolling();
	return Udp;
}

// -----------------------------------------------------------------------------------------------
// Logging
// -----------------------------------------------------------------------------------------------

void FStarhermitEngineLogger::Log(EStarhermitLogLevel Level, const FString& Message)
{
	switch (Level)
	{
	case EStarhermitLogLevel::Verbose: UE_LOG(LogStarhermit, Verbose, TEXT("%s"), *Message); break;
	case EStarhermitLogLevel::Info: UE_LOG(LogStarhermit, Log, TEXT("%s"), *Message); break;
	case EStarhermitLogLevel::Warning: UE_LOG(LogStarhermit, Warning, TEXT("%s"), *Message); break;
	case EStarhermitLogLevel::Error: UE_LOG(LogStarhermit, Error, TEXT("%s"), *Message); break;
	case EStarhermitLogLevel::None: break;
	}
}
