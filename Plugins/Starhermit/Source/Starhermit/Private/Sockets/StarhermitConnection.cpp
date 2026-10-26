// Copyright (c) 2026 Starhermit. MIT License.
#include "Sockets/StarhermitConnection.h"

#include "Core/StarhermitJson.h"
#include "Core/StarhermitRedactor.h"
#include "Core/StarhermitText.h"

#include <cmath>

FStarhermitConnection::FStarhermitConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory, const FString& InName)
	: Rest(MoveTemp(InRest))
	, Factory(MoveTemp(InFactory))
	, Name(InName)
{
}

FStarhermitConnection::~FStarhermitConnection()
{
	IStarhermitScheduler& Scheduler = Rest->GetScheduler();
	if (ConnectTimer) Scheduler.CancelTimer(ConnectTimer);
	if (ReconnectTimer) Scheduler.CancelTimer(ReconnectTimer);
	TicketRequest.Cancel();
	DetachSocket(true);
}

void FStarhermitConnection::Connect(FConnectCallback OnDone)
{
	if (State == EStarhermitConnectionState::Connected)
	{
		if (OnDone) OnDone(TStarhermitResult<FStarhermitNoContent>::Success(FStarhermitNoContent()));
		return;
	}
	if (State == EStarhermitConnectionState::Connecting || State == EStarhermitConnectionState::Reconnecting)
	{
		// Already on its way: the caller hears about the attempt in flight.
		if (OnDone)
		{
			FConnectCallback Previous = MoveTemp(PendingConnect);
			PendingConnect = [Previous, OnDone](const TStarhermitResult<FStarhermitNoContent>& Result)
			{
				if (Previous) Previous(Result);
				OnDone(Result);
			};
		}
		return;
	}

	PendingConnect = MoveTemp(OnDone);
	bAutoReconnect = true;
	ReconnectAttempts = 0;
	Open(false);
}

void FStarhermitConnection::Close()
{
	bAutoReconnect = false;
	IStarhermitScheduler& Scheduler = Rest->GetScheduler();
	if (ConnectTimer) Scheduler.CancelTimer(ConnectTimer);
	if (ReconnectTimer) Scheduler.CancelTimer(ReconnectTimer);
	ConnectTimer = ReconnectTimer = 0;
	TicketRequest.Cancel();
	if (Socket.IsValid()) SetState(EStarhermitConnectionState::Closing);
	DetachSocket(true);
	Queue.Reset();
	SetState(EStarhermitConnectionState::Disconnected);
	CompleteConnect(TStarhermitResult<FStarhermitNoContent>::Failure(FStarhermitError::Cancelled(Name + TEXT(".connect"))));
}

bool FStarhermitConnection::SendText(const FString& Text, FStarhermitError* OutError)
{
	FPending Item;
	Item.bText = true;
	Item.Text = Text;
	return Enqueue(MoveTemp(Item), FStarhermitText::ToUtf8(Text).Num(), OutError);
}

bool FStarhermitConnection::SendBinary(const TArray<uint8>& Bytes, FStarhermitError* OutError)
{
	FPending Item;
	Item.bText = false;
	Item.Bytes = Bytes;
	return Enqueue(MoveTemp(Item), Bytes.Num(), OutError);
}

bool FStarhermitConnection::Enqueue(FPending&& Item, int32 Size, FStarhermitError* OutError)
{
	const FStarhermitOptions& Options = Rest->GetOptions();
	auto Fail = [&](const FString& Message)
	{
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Protocol, Message);
		Error.OperationId = Name + TEXT(".send");
		if (OutError) *OutError = Error;
		return false;
	};

	if (Size > Options.MaxOutgoingMessageBytes)
		return Fail(FString(TEXT("A ")) + FStarhermitText::FromInt64(Size) + TEXT("-byte message exceeds the ") +
			FStarhermitText::FromInt64(Options.MaxOutgoingMessageBytes) + TEXT("-byte outgoing limit."));

	if (State == EStarhermitConnectionState::Connected && Socket.IsValid())
	{
		if (Item.bText) Socket->SendText(Item.Text);
		else Socket->SendBinary(Item.Bytes);
		return true;
	}

	if (State == EStarhermitConnectionState::Connecting || State == EStarhermitConnectionState::Reconnecting)
	{
		if (Queue.Num() >= Options.MaxOutboundQueuedMessages)
		{
			// Backpressure is explicit: the caller hears the queue is full rather than the SDK growing
			// it until memory runs out.
			return Fail(FString(TEXT("The ")) + Name + TEXT(" socket's outbound queue is full (") +
				FStarhermitText::FromInt64(Options.MaxOutboundQueuedMessages) + TEXT(" messages)."));
		}
		Queue.Add(MoveTemp(Item));
		return true;
	}

	return Fail(FString(TEXT("The ")) + Name + TEXT(" socket is not connected."));
}

void FStarhermitConnection::Flush()
{
	if (!Socket.IsValid()) return;
	TArray<FPending> Pending = MoveTemp(Queue);
	Queue.Reset();
	for (const FPending& Item : Pending)
	{
		if (Item.bText) Socket->SendText(Item.Text);
		else Socket->SendBinary(Item.Bytes);
	}
}

FStarhermitConnectionDiagnostics FStarhermitConnection::GetDiagnostics() const
{
	FStarhermitConnectionDiagnostics Diagnostics;
	Diagnostics.Name = Name;
	Diagnostics.State = State;
	Diagnostics.QueueDepth = Queue.Num();
	Diagnostics.ReconnectAttempts = ReconnectAttempts;
	Diagnostics.LastActivitySeconds = LastReceive;
	return Diagnostics;
}

void FStarhermitConnection::SetState(EStarhermitConnectionState NewState)
{
	if (State == NewState) return;
	State = NewState;
	OnStateChanged.Broadcast(NewState);
}

void FStarhermitConnection::Log(EStarhermitLogLevel Level, const FString& Message) const
{
	Rest->Log(Level, Message);
}

void FStarhermitConnection::ReportError(const FStarhermitError& Error)
{
	Log(EStarhermitLogLevel::Warning, Error.ToString());
	OnError.Broadcast(Error);
}

double FStarhermitConnection::SecondsSinceLastReceive() const
{
	return Rest->GetScheduler().NowSeconds() - LastReceive;
}

bool FStarhermitConnection::ShouldReconnectAfterClose(int32 Code) const
{
	// An authorization or policy refusal is a decision, not a hiccup. Reconnecting into it only burns
	// battery and, after a rate-limit close, digs the hole deeper.
	return !(Code == FStarhermitCloseCodes::PolicyViolation || Code == FStarhermitCloseCodes::MessageTooBig ||
		Code == FStarhermitCloseCodes::InternalError || Code == FStarhermitCloseCodes::Unauthorized ||
		Code == FStarhermitCloseCodes::Forbidden);
}

bool FStarhermitConnection::GetReconnectDelay(int32 Attempt, double& OutSeconds)
{
	const int32 Exponent = FMath::Min(Attempt - 1, 8);
	const double Base = FMath::Min(0.5 * std::pow(2.0, Exponent), 30.0);
	const double Jitter = Rest->GetRandom().NextDouble() * 0.4 - 0.2;
	OutSeconds = FMath::Max(0.1, Base * (1.0 + Jitter));
	return true;
}

void FStarhermitConnection::Open(bool bReconnect)
{
	SetState(bReconnect ? EStarhermitConnectionState::Reconnecting : EStarhermitConnectionState::Connecting);
	TWeakPtr<FStarhermitConnection> Weak(AsShared());
	ResolveCredential([Weak, bReconnect](const TStarhermitResult<FCredential>& Result)
	{
		const TSharedPtr<FStarhermitConnection> Self = Weak.Pin();
		if (!Self.IsValid()) return;
		if (Self->State != EStarhermitConnectionState::Connecting && Self->State != EStarhermitConnectionState::Reconnecting) return;
		if (Result.IsError())
		{
			Self->HandleFailure(Result.GetError(), bReconnect);
			return;
		}
		Self->OpenSocket(Result.GetValue(), bReconnect);
	});
}

void FStarhermitConnection::ResolveCredential(TFunction<void(const TStarhermitResult<FCredential>&)> OnResolved)
{
	const EStarhermitCredential Credential = GetCredential();
	const FDateTime Now = Rest->GetScheduler().UtcNow();
	switch (Credential)
	{
	case EStarhermitCredential::None:
		OnResolved(TStarhermitResult<FCredential>::Success(FCredential()));
		return;

	case EStarhermitCredential::Server:
	{
		// No ticket: a server token is fenced to its game's /server/ routes, so the ticket endpoint
		// refuses it by design, and a server has no browser between it and the handshake header.
		const TOptional<FStarhermitScopedToken> Server = Rest->GetCredentials().GetServerToken(Now);
		if (!Server.IsSet())
		{
			OnResolved(TStarhermitResult<FCredential>::Failure(FStarhermitError::FeatureUnavailable(Name + TEXT(".connect"),
				FStarhermitFeatureReasons::AdapterNotConfigured, FString(TEXT("The ")) + Name + TEXT(" socket needs a dedicated-server token. Authenticate the game server first."))));
			return;
		}
		FCredential Result;
		Result.Token = Server->Token;
		OnResolved(TStarhermitResult<FCredential>::Success(Result));
		return;
	}

	case EStarhermitCredential::Launch:
	{
		const FString Slug = GetGameSlug().IsEmpty() ? Rest->GetOptions().GameSlug : GetGameSlug();
		const TOptional<FStarhermitScopedToken> Launch = Slug.IsEmpty() ? TOptional<FStarhermitScopedToken>() : Rest->GetCredentials().GetLaunchToken(Slug, Now);
		if (!Launch.IsSet())
		{
			OnResolved(TStarhermitResult<FCredential>::Failure(FStarhermitError::FeatureUnavailable(Name + TEXT(".connect"),
				FStarhermitFeatureReasons::AdapterNotConfigured, FString(TEXT("The ")) + Name + TEXT(" socket needs a launch token for '") + Slug + TEXT("'. Acquire one first."))));
			return;
		}
		// Bought with the launch token itself, so the ticket carries its game_scope: the socket
		// reaches exactly what the token could, and no further.
		IssueTicket(EStarhermitCredential::Launch, Slug, Launch->Token, MoveTemp(OnResolved));
		return;
	}

	case EStarhermitCredential::Account:
	case EStarhermitCredential::AccountOptional:
	{
		TWeakPtr<FStarhermitConnection> Weak(AsShared());
		const bool bRequired = Credential == EStarhermitCredential::Account;
		Rest->GetSessions().AcquireAccessToken([Weak, bRequired, OnResolved = MoveTemp(OnResolved)](const FString& Token) mutable
		{
			const TSharedPtr<FStarhermitConnection> Self = Weak.Pin();
			if (!Self.IsValid()) return;
			if (Token.IsEmpty())
			{
				if (!bRequired)
				{
					OnResolved(TStarhermitResult<FCredential>::Success(FCredential()));
					return;
				}
				FStarhermitError Error;
				Error.Kind = EStarhermitErrorKind::Api;
				Error.Status = 401;
				Error.FeatureReason = FStarhermitFeatureReasons::NotSignedIn;
				Error.OperationId = Self->Name + TEXT(".connect");
				Error.Message = FString(TEXT("The ")) + Self->Name + TEXT(" socket needs a signed-in account; no session is loaded.");
				OnResolved(TStarhermitResult<FCredential>::Failure(Error));
				return;
			}
			Self->IssueTicket(EStarhermitCredential::Account, FString(), Token, MoveTemp(OnResolved));
		});
		return;
	}
	}
}

void FStarhermitConnection::IssueTicket(EStarhermitCredential Credential, const FString& Slug, const FString& FallbackToken, TFunction<void(const TStarhermitResult<FCredential>&)> OnResolved)
{
	// Fetched for this handshake and no other: the deployment spends a ticket on the handshake that
	// presents it, so a reconnect that reused one would be refused.
	FStarhermitRequest Request = FStarhermitRequest::Make(TEXT("auth.issueConnectionTicket"), TEXT("POST"), TEXT("realtime/connection-tickets"));
	Request.WithCredential(Credential);
	if (!Slug.IsEmpty()) Request.WithGameSlug(Slug);

	TWeakPtr<FStarhermitConnection> Weak(AsShared());
	const FString ConnectionName = Name;
	TicketRequest = Rest->Send(MoveTemp(Request), [Weak, FallbackToken, ConnectionName, OnResolved = MoveTemp(OnResolved)](const TStarhermitResult<FStarhermitApiResponse>& Result)
	{
		const TSharedPtr<FStarhermitConnection> Self = Weak.Pin();
		if (!Self.IsValid()) return;
		if (Result.IsError())
		{
			if (Result.GetError().IsNotFound())
			{
				// Only a deployment that predates tickets earns the fallback. Any other refusal is the
				// answer the handshake itself would get, and is reported as one.
				Self->Log(EStarhermitLogLevel::Info, FString(TEXT("The deployment issues no connection tickets; the ")) + ConnectionName + TEXT(" socket presents its token instead."));
				FCredential Credential;
				Credential.Token = FallbackToken;
				OnResolved(TStarhermitResult<FCredential>::Success(Credential));
				return;
			}
			OnResolved(TStarhermitResult<FCredential>::Failure(Result.GetError()));
			return;
		}
		FStarhermitJsonValue Json;
		FString Ticket;
		if (!FStarhermitJsonValue::ParseUtf8(Result.GetValue().Body, Json) || !Json[TEXT("ticket")].TryGetString(Ticket) || Ticket.IsEmpty())
		{
			FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Serialization, TEXT("The connection-ticket response carried no ticket."));
			Error.OperationId = TEXT("auth.issueConnectionTicket");
			OnResolved(TStarhermitResult<FCredential>::Failure(Error));
			return;
		}
		FCredential Credential;
		Credential.Ticket = Ticket;
		OnResolved(TStarhermitResult<FCredential>::Success(Credential));
	});
}

FString FStarhermitConnection::BuildUrl(const FString& CredentialName, const FString& CredentialValue) const
{
	TArray<TPair<FString, FString>> Query;
	BuildQuery(Query);
	if (!CredentialName.IsEmpty() && !CredentialValue.IsEmpty())
		Query.Emplace(CredentialName, CredentialValue);

	FString Url = Rest->GetOptions().ResolveWebSocketBaseUrl();
	const FString Path = GetPath();
	Url.Append(Path.StartsWith(TEXT("/")) ? Path.RightChop(1) : Path);
	for (int32 I = 0; I < Query.Num(); ++I)
	{
		Url.AppendChar(I == 0 ? '?' : '&');
		Url.Append(FStarhermitText::UrlEncode(Query[I].Key));
		Url.AppendChar('=');
		Url.Append(FStarhermitText::UrlEncode(Query[I].Value));
	}
	return Url;
}

void FStarhermitConnection::OpenSocket(const FCredential& Credential, bool bReconnect)
{
	DetachSocket(true);

	TArray<TPair<FString, FString>> Headers;
	FString Url;
	if (!Credential.Ticket.IsEmpty())
	{
		// The ticket is the handshake's only credential: sending the bearer token beside it would put
		// back on the wire the thing the ticket exists to keep off it.
		Url = BuildUrl(TEXT("ticket"), Credential.Ticket);
	}
	else if (!Credential.Token.IsEmpty())
	{
		// A deployment without tickets, or a server token: the header where the platform allows one,
		// and the query because a browser cannot set a handshake header. Redacted from every log.
		Headers.Emplace(FString(TEXT("Authorization")), FString(TEXT("Bearer ")) + Credential.Token);
		Url = BuildUrl(TEXT("access_token"), Credential.Token);
	}
	else
	{
		Url = BuildUrl(FString(), FString());
	}
	Headers.Emplace(FString(TEXT("User-Agent")), Rest->GetUserAgent());

	const uint64 Generation = ++SocketGeneration;
	TWeakPtr<FStarhermitConnection> Weak(AsShared());
	FStarhermitWebSocketEvents Events;
	Events.OnConnected = [Weak, Generation, bReconnect]()
	{
		if (const TSharedPtr<FStarhermitConnection> Self = Weak.Pin()) Self->HandleConnected(Generation, bReconnect);
	};
	Events.OnConnectionError = [Weak, Generation](const FString& Error)
	{
		if (const TSharedPtr<FStarhermitConnection> Self = Weak.Pin()) Self->HandleConnectionError(Generation, Error);
	};
	Events.OnClosed = [Weak, Generation](int32 Code, const FString& Reason, bool bClean)
	{
		if (const TSharedPtr<FStarhermitConnection> Self = Weak.Pin()) Self->HandleClosed(Generation, Code, Reason, bClean);
	};
	Events.OnText = [Weak, Generation](const FString& Text)
	{
		const TSharedPtr<FStarhermitConnection> Self = Weak.Pin();
		if (!Self.IsValid() || Generation != Self->SocketGeneration) return;
		Self->LastReceive = Self->Rest->GetScheduler().NowSeconds();
		Self->HandleText(Text);
	};
	Events.OnBinary = [Weak, Generation](const TArray<uint8>& Bytes)
	{
		const TSharedPtr<FStarhermitConnection> Self = Weak.Pin();
		if (!Self.IsValid() || Generation != Self->SocketGeneration) return;
		Self->LastReceive = Self->Rest->GetScheduler().NowSeconds();
		Self->HandleBinary(Bytes);
	};

	Log(EStarhermitLogLevel::Verbose, FString(TEXT("Opening ")) + FStarhermitRedactor::RedactUrl(Url));
	Socket = Factory->Create(Url, Headers, MoveTemp(Events)).ToSharedPtr();

	IStarhermitScheduler& Scheduler = Rest->GetScheduler();
	if (ConnectTimer) Scheduler.CancelTimer(ConnectTimer);
	ConnectTimer = Scheduler.Schedule(Rest->GetOptions().ConnectTimeoutSeconds, [Weak, Generation]()
	{
		const TSharedPtr<FStarhermitConnection> Self = Weak.Pin();
		if (!Self.IsValid() || Generation != Self->SocketGeneration) return;
		Self->ConnectTimer = 0;
		if (Self->State != EStarhermitConnectionState::Connecting && Self->State != EStarhermitConnectionState::Reconnecting) return;
		const bool bWasReconnect = Self->State == EStarhermitConnectionState::Reconnecting;
		Self->DetachSocket(true);
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Timeout, FString(TEXT("Connecting the ")) + Self->Name + TEXT(" socket timed out."));
		Error.OperationId = Self->Name + TEXT(".connect");
		Self->HandleFailure(Error, bWasReconnect);
	});

	Socket->Connect();
}

void FStarhermitConnection::HandleConnected(uint64 Generation, bool bReconnect)
{
	if (Generation != SocketGeneration) return;
	if (ConnectTimer)
	{
		Rest->GetScheduler().CancelTimer(ConnectTimer);
		ConnectTimer = 0;
	}
	LastReceive = Rest->GetScheduler().NowSeconds();
	ReconnectAttempts = 0;
	SetState(EStarhermitConnectionState::Connected);
	Log(EStarhermitLogLevel::Info, FString(TEXT("The ")) + Name + TEXT(" socket is connected."));
	OnOpened(bReconnect);
	Flush();
	CompleteConnect(TStarhermitResult<FStarhermitNoContent>::Success(FStarhermitNoContent()));
}

void FStarhermitConnection::HandleConnectionError(uint64 Generation, const FString& Error)
{
	if (Generation != SocketGeneration) return;
	const bool bReconnect = State == EStarhermitConnectionState::Reconnecting || State == EStarhermitConnectionState::Connected;
	DetachSocket(false);
	FStarhermitError Failure = FStarhermitError::Make(EStarhermitErrorKind::Transport, FString(TEXT("The ")) + Name + TEXT(" socket could not connect: ") + Error);
	Failure.OperationId = Name + TEXT(".connect");
	HandleFailure(Failure, bReconnect);
}

void FStarhermitConnection::HandleClosed(uint64 Generation, int32 Code, const FString& Reason, bool bClean)
{
	if (Generation != SocketGeneration) return;
	const bool bWasConnected = State == EStarhermitConnectionState::Connected;
	DetachSocket(false);
	Log(EStarhermitLogLevel::Info, FString(TEXT("The ")) + Name + TEXT(" socket closed (") + FStarhermitText::FromInt64(Code) + TEXT(")."));
	OnClosed.Broadcast(Code, Reason);

	if (!bAutoReconnect)
	{
		SetState(EStarhermitConnectionState::Disconnected);
		return;
	}
	if (!ShouldReconnectAfterClose(Code))
	{
		Log(EStarhermitLogLevel::Warning, FString(TEXT("The ")) + Name + TEXT(" socket will not reconnect after close code ") + FStarhermitText::FromInt64(Code) + TEXT("."));
		Queue.Reset();
		SetState(EStarhermitConnectionState::Faulted);
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Protocol, FString(TEXT("The server closed the ")) + Name +
			TEXT(" socket (") + FStarhermitText::FromInt64(Code) + TEXT(")") + (Reason.IsEmpty() ? FString() : FString(TEXT(": ")) + Reason));
		Error.Status = Code;
		Error.OperationId = Name + TEXT(".close");
		CompleteConnect(TStarhermitResult<FStarhermitNoContent>::Failure(Error));
		ReportError(Error);
		return;
	}
	if (!bWasConnected && State == EStarhermitConnectionState::Connecting)
	{
		// Closed during the first handshake: report it rather than retrying silently.
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Transport, FString(TEXT("The ")) + Name + TEXT(" socket closed during the handshake."));
		Error.Status = Code;
		Error.OperationId = Name + TEXT(".connect");
		HandleFailure(Error, false);
		return;
	}
	ScheduleReconnect();
}

void FStarhermitConnection::HandleFailure(const FStarhermitError& Error, bool bReconnect)
{
	if (ConnectTimer)
	{
		Rest->GetScheduler().CancelTimer(ConnectTimer);
		ConnectTimer = 0;
	}

	if (!bReconnect)
	{
		// The first connect reports to its caller; it does not loop on its own.
		Queue.Reset();
		SetState(EStarhermitConnectionState::Faulted);
		CompleteConnect(TStarhermitResult<FStarhermitNoContent>::Failure(Error));
		ReportError(Error);
		return;
	}

	const bool bRefused = (Error.Kind == EStarhermitErrorKind::Api && (Error.Status == 401 || Error.Status == 403)) ||
		Error.Kind == EStarhermitErrorKind::FeatureUnavailable;
	if (bRefused)
	{
		Log(EStarhermitLogLevel::Warning, FString(TEXT("The ")) + Name + TEXT(" socket cannot reauthenticate; giving up."));
		Queue.Reset();
		SetState(EStarhermitConnectionState::Faulted);
		OnReconnectRefused(Error);
		ReportError(Error);
		return;
	}

	Log(EStarhermitLogLevel::Verbose, FString(TEXT("The ")) + Name + TEXT(" socket reconnect attempt failed: ") + Error.Message);
	ScheduleReconnect();
}

void FStarhermitConnection::ScheduleReconnect()
{
	if (!bAutoReconnect)
	{
		SetState(EStarhermitConnectionState::Disconnected);
		return;
	}
	SetState(EStarhermitConnectionState::Reconnecting);
	++ReconnectAttempts;

	double Delay = 0;
	const bool bBudget = Rest->GetRetryBudget().TryConsume(Rest->GetScheduler().NowSeconds());
	if (!bBudget || !GetReconnectDelay(ReconnectAttempts, Delay))
	{
		Queue.Reset();
		SetState(EStarhermitConnectionState::Faulted);
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Transport, FString(TEXT("The ")) + Name +
			(bBudget ? TEXT(" socket gave up reconnecting.") : TEXT(" socket stopped reconnecting: the client's retry budget is exhausted.")));
		Error.OperationId = Name + TEXT(".reconnect");
		ReportError(Error);
		return;
	}

	TWeakPtr<FStarhermitConnection> Weak(AsShared());
	ReconnectTimer = Rest->GetScheduler().Schedule(Delay, [Weak]()
	{
		const TSharedPtr<FStarhermitConnection> Self = Weak.Pin();
		if (!Self.IsValid()) return;
		Self->ReconnectTimer = 0;
		if (Self->State != EStarhermitConnectionState::Reconnecting) return;
		Self->Open(true);
	});
}

void FStarhermitConnection::ForceReconnect(const FString& Why)
{
	if (State != EStarhermitConnectionState::Connected) return;
	Log(EStarhermitLogLevel::Warning, FString(TEXT("The ")) + Name + TEXT(" socket is being reopened: ") + Why);
	DetachSocket(true);
	OnClosed.Broadcast(FStarhermitCloseCodes::Abnormal, Why);
	ScheduleReconnect();
}

void FStarhermitConnection::DetachSocket(bool bClose)
{
	if (!Socket.IsValid()) return;
	// Bumping the generation first makes every late callback from the old socket a no-op.
	++SocketGeneration;
	const TSharedPtr<IStarhermitWebSocket> Old = Socket;
	Socket.Reset();
	if (bClose) Old->Close(FStarhermitCloseCodes::Normal, TEXT("Closing"));
}

void FStarhermitConnection::CompleteConnect(const TStarhermitResult<FStarhermitNoContent>& Result)
{
	if (!PendingConnect) return;
	FConnectCallback Callback = MoveTemp(PendingConnect);
	PendingConnect = nullptr;
	Callback(Result);
}
