// Copyright (c) 2026 Starhermit. MIT License.
#include "Sockets/StarhermitVoiceConnection.h"

#include "Core/StarhermitJson.h"
#include "Core/StarhermitText.h"

namespace
{
	/** Reconnect schedule from the spec: about a minute in all, then give up and say so. */
	const double ReconnectSchedule[] = {0.5, 1.0, 2.0, 4.0, 8.0, 15.0, 15.0};
	constexpr int32 MaxReconnectAttempts = 7;
	constexpr double UdpProbeSeconds = 1.0;
	constexpr double UdpDownAfterSeconds = 3.0;
}

FStarhermitVoiceConnection::FStarhermitVoiceConnection(
	TSharedRef<FStarhermitRestClient> InRest,
	TSharedRef<IStarhermitWebSocketFactory> InFactory,
	const FString& InRoomId,
	EStarhermitVoiceProtocol InProtocol)
	: FStarhermitConnection(MoveTemp(InRest), MoveTemp(InFactory), TEXT("voice"))
	, RoomId(InRoomId)
	, Protocol(InProtocol)
{
}

FStarhermitVoiceConnection::~FStarhermitVoiceConnection()
{
	IStarhermitScheduler& Scheduler = GetRest().GetScheduler();
	if (KeepaliveTimer) Scheduler.CancelTimer(KeepaliveTimer);
	if (UdpTimer) Scheduler.CancelTimer(UdpTimer);
	if (UdpSocket.IsValid()) UdpSocket->Close();
}

double FStarhermitVoiceConnection::Now() const
{
	return GetRest().GetScheduler().NowSeconds();
}

void FStarhermitVoiceConnection::BuildQuery(TArray<TPair<FString, FString>>& Query) const
{
	Query.Emplace(FString(TEXT("roomId")), RoomId);
	if (Protocol == EStarhermitVoiceProtocol::V2) Query.Emplace(FString(TEXT("proto")), FString(TEXT("2")));
}

// -----------------------------------------------------------------------------------------------
// Control frames
// -----------------------------------------------------------------------------------------------

bool FStarhermitVoiceConnection::SendControl(const FString& Type, TFunction<void(FStarhermitJsonWriter&)> Members)
{
	FStarhermitJsonWriter Writer;
	Writer.BeginObject().Key(TEXT("type")).Value(Type);
	if (Members) Members(Writer);
	Writer.EndObject();
	return SendText(Writer.Take());
}

bool FStarhermitVoiceConnection::SetMuted(bool bInMuted)
{
	bMuted = bInMuted;
	return SendControl(TEXT("mute"), [bInMuted](FStarhermitJsonWriter& W) { W.Key(TEXT("muted")).Value(bInMuted); });
}

bool FStarhermitVoiceConnection::SetDeafened(bool bInDeafened)
{
	bDeafened = bInDeafened;
	return SendControl(TEXT("deafen"), [bInDeafened](FStarhermitJsonWriter& W) { W.Key(TEXT("deafened")).Value(bInDeafened); });
}

bool FStarhermitVoiceConnection::SetSpeaking(bool bSpeaking)
{
	return SendControl(TEXT("speaking"), [bSpeaking](FStarhermitJsonWriter& W) { W.Key(TEXT("speaking")).Value(bSpeaking); });
}

bool FStarhermitVoiceConnection::SendRtc(const FString& ToUserId, const FStarhermitJsonValue& Payload)
{
	return SendControl(TEXT("rtc"), [ToUserId, Payload](FStarhermitJsonWriter& W) { W.Key(TEXT("to")).Value(ToUserId).Key(TEXT("payload")).Value(Payload); });
}

bool FStarhermitVoiceConnection::SetMinimumReceiveCodec(int32 MinCodec)
{
	RequestedMinCodec = FMath::Clamp(MinCodec, 0, FStarhermitVoiceCodecs::CodecCount - 1);
	if (Protocol != EStarhermitVoiceProtocol::V2) return false;
	const int32 Value = RequestedMinCodec;
	return SendControl(TEXT("receive"), [Value](FStarhermitJsonWriter& W) { W.Key(TEXT("minCodec")).Value(Value); });
}

// -----------------------------------------------------------------------------------------------
// Sending audio
// -----------------------------------------------------------------------------------------------

bool FStarhermitVoiceConnection::SubmitCapturedFrame(const int16* Samples320)
{
	if (Protocol == EStarhermitVoiceProtocol::V1)
	{
		TArray<uint8> Pcm;
		int32 Unused = 0;
		Pcm = FStarhermitVoiceCodecs::Encode(EStarhermitVoiceCodec::Pcm16, Samples320, Unused);
		return SendBinary(Pcm);
	}

	Ladder.Tick(Now());
	const FStarhermitVoiceActivityDetector::FDecision Decision = Vad.Process(Samples320);
	if (!Decision.bSend) return true; // silence is not sent: no gap appears in the sequence
	bool bOk = true;
	if (Decision.bSendPreRoll) bOk = SendEncoded(Vad.GetPreRoll().GetData(), true);
	return SendEncoded(Samples320, Decision.bMarker) && bOk;
}

bool FStarhermitVoiceConnection::SendFrame(const int16* Samples320, bool bMarker)
{
	if (Protocol == EStarhermitVoiceProtocol::V1)
	{
		int32 Unused = 0;
		return SendBinary(FStarhermitVoiceCodecs::Encode(EStarhermitVoiceCodec::Pcm16, Samples320, Unused));
	}
	return SendEncoded(Samples320, bMarker);
}

bool FStarhermitVoiceConnection::SendEncoded(const int16* Samples320, bool bMarker)
{
	FStarhermitVoiceFrameHeader Header;
	Header.Codec = Ladder.GetCodec();
	Header.bMarker = bMarker;
	Header.Sequence = SendSequence;
	const TArray<uint8> Frame = FStarhermitVoiceCodecs::EncodeFrame(Header, Samples320, AdpcmIndex);

	bool bSent;
	if (bUdpUp && Udp.IsValid() && UdpSocket.IsValid())
	{
		UdpSocket->Send(Udp->SealAudio(Frame));
		bSent = true;
	}
	else
	{
		FStarhermitError Error;
		bSent = SendBinary(Frame, &Error);
		// A refused send (queue full while reconnecting) is congestion: older frames are dropped,
		// never queued late.
		if (!bSent) Ladder.OnSendBacklog(Now());
	}
	if (bSent) ++SendSequence; // the sequence counts frames sent
	return bSent;
}

// -----------------------------------------------------------------------------------------------
// Receiving
// -----------------------------------------------------------------------------------------------

void FStarhermitVoiceConnection::HandleBinary(const TArray<uint8>& Bytes)
{
	HandleDownlink(Bytes.GetData(), Bytes.Num());
}

void FStarhermitVoiceConnection::HandleDownlink(const uint8* Data, int32 Size)
{
	// [16-byte sender id in .NET layout][frame]. Too short to attribute: dropped, not guessed at.
	if (Size < 16) return;
	const FString Sender = FStarhermitText::GuidFromDotNetBytes(Data);
	const uint8* Frame = Data + 16;
	const int32 FrameSize = Size - 16;

	FStarhermitVoiceFrameHeader Header;
	TArray<int16> Pcm;
	if (Protocol == EStarhermitVoiceProtocol::V2)
	{
		const uint8* Payload = nullptr;
		int32 PayloadSize = 0;
		if (!FStarhermitVoiceCodecs::ParseFrame(Frame, FrameSize, Header, Payload, PayloadSize)) return;
		if (!FStarhermitVoiceCodecs::Decode(Header.Codec, Payload, PayloadSize, Pcm)) return;
	}
	else
	{
		// v1 carries bare PCM of the shared 20 ms / 16 kHz convention and no sequence.
		if (!FStarhermitVoiceCodecs::Decode(EStarhermitVoiceCodec::Pcm16, Frame, FrameSize, Pcm)) return;
		Header.Codec = EStarhermitVoiceCodec::Pcm16;
	}

	const double At = Now();
	TSharedPtr<FStarhermitVoiceJitterBuffer>& Buffer = Buffers.FindOrAdd(Sender);
	if (!Buffer.IsValid()) Buffer = MakeShared<FStarhermitVoiceJitterBuffer>().ToSharedPtr();
	if (Protocol == EStarhermitVoiceProtocol::V2)
	{
		Monitor.OnFrame(Sender, Header.Sequence, At);
		if (!Buffer->Push(Header.Sequence, Header.bMarker, Pcm, At)) Monitor.OnLate(At);
		int32 MinCodec;
		if (bAdaptReceiveCodec && Monitor.Evaluate(At, MinCodec)) SetMinimumReceiveCodec(MinCodec);
	}
	OnAudioReceived.Broadcast(Sender, Header, Pcm);
}

bool FStarhermitVoiceConnection::PullPlayout(const FString& SenderUserId, TArray<int16>& OutSamples320)
{
	TSharedPtr<FStarhermitVoiceJitterBuffer>* Buffer = Buffers.Find(SenderUserId);
	if (!Buffer || !Buffer->IsValid())
	{
		OutSamples320.SetNumZeroed(FStarhermitVoiceCodecs::FrameSamples);
		return false;
	}
	return (*Buffer)->Pull(OutSamples320);
}

TArray<FString> FStarhermitVoiceConnection::GetSenders() const
{
	TArray<FString> Out;
	for (const auto& Pair : Buffers) Out.Add(Pair.Key);
	return Out;
}

void FStarhermitVoiceConnection::HandleText(const FString& Text)
{
	FStarhermitJsonValue Frame;
	if (!FStarhermitJsonValue::Parse(Text, Frame) || !Frame.IsObject()) return;
	const FString Event = Frame[TEXT("event")].AsString();
	const FStarhermitJsonValue& Data = Frame[TEXT("data")];
	if (Event.IsEmpty()) return;

	auto Read = [&Data](auto& Model) { StarhermitReadJson(Data, Model); };

	if (Event.Equals(TEXT("voice.roster"), ESearchCase::CaseSensitive))
	{
		FStarhermitVoiceRosterEvent Model;
		Read(Model);
		OnRoster.Broadcast(Model);
	}
	else if (Event.Equals(TEXT("voice.participant_joined"), ESearchCase::CaseSensitive))
	{
		FStarhermitVoiceParticipantJoinedEvent Model;
		Read(Model);
		OnParticipantJoined.Broadcast(Model);
	}
	else if (Event.Equals(TEXT("voice.participant_left"), ESearchCase::CaseSensitive))
	{
		FStarhermitVoiceParticipantEvent Model;
		Read(Model);
		Buffers.Remove(Model.UserId);
		OnParticipantLeft.Broadcast(Model);
	}
	else if (Event.Equals(TEXT("voice.participant_away"), ESearchCase::CaseSensitive))
	{
		FStarhermitVoiceParticipantEvent Model;
		Read(Model);
		OnParticipantAway.Broadcast(Model);
	}
	else if (Event.Equals(TEXT("voice.mute_changed"), ESearchCase::CaseSensitive))
	{
		FStarhermitVoiceMuteChangedEvent Model;
		Read(Model);
		OnMuteChanged.Broadcast(Model);
	}
	else if (Event.Equals(TEXT("voice.deafened"), ESearchCase::CaseSensitive))
	{
		FStarhermitVoiceDeafenedEvent Model;
		Read(Model);
		OnDeafened.Broadcast(Model);
	}
	else if (Event.Equals(TEXT("voice.speaking"), ESearchCase::CaseSensitive))
	{
		FStarhermitVoiceSpeakingEvent Model;
		Read(Model);
		OnSpeaking.Broadcast(Model);
	}
	else if (Event.Equals(TEXT("voice.rtc"), ESearchCase::CaseSensitive))
	{
		FStarhermitVoiceRtcEvent Model;
		Read(Model);
		OnRtc.Broadcast(Model);
	}
	else if (Event.Equals(TEXT("voice.session"), ESearchCase::CaseSensitive))
	{
		FStarhermitVoiceSessionEvent Model;
		Read(Model);
		HandleSession(Model);
	}
	else if (Event.Equals(TEXT("voice.pong"), ESearchCase::CaseSensitive))
	{
		int64 Id;
		if (Data[TEXT("id")].TryGetInt64(Id))
		{
			if (const double* Sent = PingsInFlight.Find(Id))
			{
				Ladder.OnRoundTrip(Now() - *Sent, Now());
				PingsInFlight.Remove(Id);
			}
		}
	}
	else if (Event.Equals(TEXT("voice.uplink"), ESearchCase::CaseSensitive))
	{
		FStarhermitVoiceUplinkEvent Model;
		Read(Model);
		Ladder.OnUplinkReport(Model.Received, Model.Lost, Now());
		OnUplink.Broadcast(Model);
	}
	else
	{
		OnUnknownEvent.Broadcast(Event, Data);
	}
}

// -----------------------------------------------------------------------------------------------
// Lifecycle, keepalive, reconnection
// -----------------------------------------------------------------------------------------------

void FStarhermitVoiceConnection::OnOpened(bool bReconnect)
{
	// Restate what the server must know on every connect: mute (persisted, but restating is cheap and
	// covers a lapsed seat), deafen and the receive floor.
	if (bMuted) SetMuted(true);
	if (bDeafened) SetDeafened(true);
	if (Protocol == EStarhermitVoiceProtocol::V2 && RequestedMinCodec > 0) SetMinimumReceiveCodec(RequestedMinCodec);

	// A new connection gets a new UDP key and id; the old session is dead.
	StopUdp();
	Session.Reset();
	PingsInFlight.Empty();
	if (Protocol == EStarhermitVoiceProtocol::V2) StartKeepalive();
}

void FStarhermitVoiceConnection::HandleSession(const FStarhermitVoiceSessionEvent& Event)
{
	Session = Event;
	OnSession.Broadcast(Event);
	StartKeepalive();

	if (!Event.Udp.IsSet()) return;
	const TSharedPtr<IStarhermitUdpSocketFactory>& Factory = GetRest().GetOptions().UdpSocketFactory;
	if (!Factory.IsValid()) return;

	const FStarhermitVoiceUdpOffer& Offer = Event.Udp.GetValue();
	Udp = FStarhermitVoiceUdpSession::Create(Offer.ConnectionId, Offer.Key);
	if (!Udp.IsValid() || Offer.Host.IsEmpty() || Offer.Port <= 0)
	{
		Log(EStarhermitLogLevel::Warning, TEXT("The relay's UDP offer was unusable; voice stays on the WebSocket."));
		Udp.Reset();
		return;
	}

	TWeakPtr<FStarhermitConnection> Weak(AsShared());
	const uint64 Generation = ++UdpGeneration;
	UdpSocket = Factory->Open(Offer.Host, Offer.Port, [Weak, Generation](const TArray<uint8>& Datagram)
	{
		const TSharedPtr<FStarhermitConnection> Self = Weak.Pin();
		if (!Self.IsValid()) return;
		FStarhermitVoiceConnection* Voice = static_cast<FStarhermitVoiceConnection*>(Self.Get());
		if (Voice->UdpGeneration != Generation) return;
		Voice->HandleUdpDatagram(Datagram);
	});
	if (!UdpSocket.IsValid())
	{
		Udp.Reset();
		return;
	}
	UdpTick(Generation);
}

void FStarhermitVoiceConnection::StartKeepalive()
{
	IStarhermitScheduler& Scheduler = GetRest().GetScheduler();
	if (KeepaliveTimer) Scheduler.CancelTimer(KeepaliveTimer);
	const uint64 Generation = ++KeepaliveGeneration;
	const double Interval = Session.IsSet() && Session->PingIntervalMs > 0 ? Session->PingIntervalMs / 1000.0 : 2.0;
	TWeakPtr<FStarhermitConnection> Weak(AsShared());
	KeepaliveTimer = Scheduler.Schedule(Interval, [Weak, Generation]()
	{
		if (const TSharedPtr<FStarhermitConnection> Self = Weak.Pin())
			static_cast<FStarhermitVoiceConnection*>(Self.Get())->Keepalive(Generation);
	});
}

void FStarhermitVoiceConnection::Keepalive(uint64 Generation)
{
	KeepaliveTimer = 0;
	if (Generation != KeepaliveGeneration || !IsConnected()) return;

	if (SecondsSinceLastReceive() > DeadAfterSeconds)
	{
		// Heard nothing at all (pong, event or audio): the socket is dead even if TCP has not noticed.
		StopUdp();
		ForceReconnect(TEXT("nothing heard for 6 s"));
		return;
	}

	const int64 Id = ++NextPingId;
	PingsInFlight.Add(Id, Now());
	SendControl(TEXT("ping"), [Id](FStarhermitJsonWriter& W) { W.Key(TEXT("id")).Value(Id); });
	StartKeepalive();
}

bool FStarhermitVoiceConnection::GetReconnectDelay(int32 Attempt, double& OutSeconds)
{
	if (Protocol == EStarhermitVoiceProtocol::V1) return FStarhermitConnection::GetReconnectDelay(Attempt, OutSeconds);
	if (Attempt > MaxReconnectAttempts) return false;
	OutSeconds = ReconnectSchedule[Attempt - 1];
	// A reconnect that failed may have found the held seat gone (the grace ran out): join the room
	// again over REST before the next attempt. A rejoin of a seat that still exists is harmless.
	if (Attempt >= 2) RejoinRoom();
	return true;
}

void FStarhermitVoiceConnection::OnReconnectRefused(const FStarhermitError& Error)
{
	RejoinRoom();
}

void FStarhermitVoiceConnection::RejoinRoom()
{
	if (bRejoinInFlight) return;
	bRejoinInFlight = true;
	FStarhermitRequest Request = FStarhermitRequest::Make(TEXT("voice.joinRoom"), TEXT("POST"), TEXT("voice/rooms/{roomId}/join"), {RoomId});
	TWeakPtr<FStarhermitConnection> Weak(AsShared());
	GetRest().Send(MoveTemp(Request), [Weak](const TStarhermitResult<FStarhermitApiResponse>& Result)
	{
		const TSharedPtr<FStarhermitConnection> Self = Weak.Pin();
		if (!Self.IsValid()) return;
		FStarhermitVoiceConnection* Voice = static_cast<FStarhermitVoiceConnection*>(Self.Get());
		Voice->bRejoinInFlight = false;
		if (Result.IsError()) Voice->Log(EStarhermitLogLevel::Warning, FString(TEXT("Rejoining the voice room failed: ")) + Result.GetError().Message);
	});
}

// -----------------------------------------------------------------------------------------------
// UDP transport
// -----------------------------------------------------------------------------------------------

void FStarhermitVoiceConnection::StopUdp()
{
	++UdpGeneration;
	if (UdpTimer) GetRest().GetScheduler().CancelTimer(UdpTimer);
	UdpTimer = 0;
	if (UdpSocket.IsValid()) UdpSocket->Close();
	UdpSocket.Reset();
	Udp.Reset();
	if (bUdpUp)
	{
		bUdpUp = false;
		OnTransportChanged.Broadcast(false);
	}
	LastUdpPong = -1;
}

void FStarhermitVoiceConnection::UdpTick(uint64 Generation)
{
	UdpTimer = 0;
	if (Generation != UdpGeneration || !Udp.IsValid() || !UdpSocket.IsValid()) return;

	// No pong for 3 s: back to the WebSocket for both directions, and keep probing.
	if (bUdpUp && Now() - LastUdpPong > UdpDownAfterSeconds)
	{
		bUdpUp = false;
		SendControl(TEXT("transport"), [](FStarhermitJsonWriter& W) { W.Key(TEXT("udp")).Value(false); });
		OnTransportChanged.Broadcast(false);
	}

	uint8 Ping[8];
	const uint64 Counter = ++UdpPingCounter;
	for (int32 I = 0; I < 8; ++I) Ping[I] = static_cast<uint8>((Counter >> (8 * I)) & 0xFF);
	UdpSocket->Send(Udp->SealPing(Ping));

	TWeakPtr<FStarhermitConnection> Weak(AsShared());
	UdpTimer = GetRest().GetScheduler().Schedule(UdpProbeSeconds, [Weak, Generation]()
	{
		if (const TSharedPtr<FStarhermitConnection> Self = Weak.Pin())
			static_cast<FStarhermitVoiceConnection*>(Self.Get())->UdpTick(Generation);
	});
}

void FStarhermitVoiceConnection::HandleUdpDatagram(const TArray<uint8>& Datagram)
{
	if (!Udp.IsValid()) return;
	FStarhermitVoiceUdpSession::FOpened Opened;
	if (!Udp->Open(Datagram.GetData(), Datagram.Num(), Opened)) return; // nothing is answered to an invalid datagram

	if (Opened.Type == FStarhermitVoiceUdpDatagram::RelayPong)
	{
		LastUdpPong = Now();
		if (!bUdpUp)
		{
			// After the first pong: send audio over UDP and ask for UDP downlink.
			bUdpUp = true;
			SendControl(TEXT("transport"), [](FStarhermitJsonWriter& W) { W.Key(TEXT("udp")).Value(true); });
			OnTransportChanged.Broadcast(true);
		}
		return;
	}
	HandleDownlink(Opened.Plaintext.GetData(), Opened.Plaintext.Num());
}
