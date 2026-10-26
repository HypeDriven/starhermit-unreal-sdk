#include "TestFramework.h"
#include "Fakes.h"

#include "Core/StarhermitRestClient.h"
#include "Sockets/StarhermitVoiceConnection.h"
#include "Voice/StarhermitVoiceProcessing.h"

#include <cmath>

namespace
{
	const TCHAR* Room = TEXT("aaaaaaaa-0000-0000-0000-000000000001");
	const TCHAR* Peer = TEXT("00112233-4455-6677-8899-aabbccddeeff");

	class FFakeUdpSocket : public IStarhermitUdpSocket
	{
	public:
		TArray<TArray<uint8>> Sent;
		bool bClosed = false;
		TFunction<void(const TArray<uint8>&)> Deliver;
		virtual void Send(const TArray<uint8>& Datagram) override { Sent.Add(Datagram); }
		virtual void Close() override { bClosed = true; }
	};

	class FFakeUdpFactory : public IStarhermitUdpSocketFactory
	{
	public:
		TSharedPtr<FFakeUdpSocket> Socket;
		FString Host;
		int32 Port = 0;
		virtual TSharedPtr<IStarhermitUdpSocket> Open(const FString& InHost, int32 InPort, TFunction<void(const TArray<uint8>&)> OnDatagram) override
		{
			Host = InHost;
			Port = InPort;
			Socket = MakeShared<FFakeUdpSocket>().ToSharedPtr();
			Socket->Deliver = OnDatagram;
			return Socket;
		}
	};

	struct FVoiceHarness
	{
		TSharedRef<FFakeTransport> Transport = MakeShared<FFakeTransport>();
		TSharedRef<FFakeScheduler> Scheduler = MakeShared<FFakeScheduler>();
		TSharedRef<FFakeSocketFactory> Sockets = MakeShared<FFakeSocketFactory>();
		TSharedRef<FFakeUdpFactory> Udp = MakeShared<FFakeUdpFactory>();
		TSharedPtr<FStarhermitRestClient> Rest;
		TSharedPtr<FStarhermitVoiceConnection> Voice;

		explicit FVoiceHarness(EStarhermitVoiceProtocol Protocol = EStarhermitVoiceProtocol::V2)
		{
			FStarhermitOptions Options;
			Options.ApiBaseUrl = TEXT("https://api.test/api/v1/");
			Options.Transport = Transport;
			Options.Scheduler = Scheduler;
			Options.UdpSocketFactory = Udp;
			Options.Retry.BudgetCapacity = 100;
			auto Sessions = MakeShared<FStarhermitSessionManager>(MakeShared<FStarhermitMemoryTokenStore>(), Scheduler, 60.0);
			Sessions->Set(FStarhermitSession(MakeJwt(TEXT("{\"sub\":\"u\",\"exp\":4102444800}")), TEXT("r")));
			Rest = MakeShared<FStarhermitRestClient>(Options, Sessions, MakeShared<FStarhermitScopedCredentials>()).ToSharedPtr();
			Voice = MakeShared<FStarhermitVoiceConnection>(Rest.ToSharedRef(), Sockets, Room, Protocol).ToSharedPtr();
			Transport->Route(TEXT("connection-tickets"), FFakeReply::Json(200, TEXT("{\"ticket\":\"t\",\"expiresIn\":30}")));
			Transport->Route(TEXT("/join"), FFakeReply::Json(200, TEXT("{}")));
		}

		FFakeSocket& Connect()
		{
			Voice->Connect();
			Sockets->Last().AcceptConnection();
			return Sockets->Last();
		}

		void Event(const FString& Json) { Sockets->Last().ServerText(Json); }
	};

	TArray<int16> Tone(double Amplitude, int32 Offset = 0)
	{
		TArray<int16> S;
		for (int N = 0; N < 320; ++N) S.Add(static_cast<int16>(Amplitude * std::sin(2 * M_PI * 440 * (N + Offset) / 16000.0)));
		return S;
	}

	TArray<int16> Silence() { TArray<int16> S; S.SetNumZeroed(320); return S; }

	TArray<uint8> Downlink(const TCHAR* Sender, EStarhermitVoiceCodec Codec, uint16 Sequence, bool bMarker, const TArray<int16>& Pcm)
	{
		TArray<uint8> Out;
		Out.SetNumZeroed(16);
		FStarhermitText::GuidToDotNetBytes(Sender, Out.GetData());
		FStarhermitVoiceFrameHeader Header;
		Header.Codec = Codec;
		Header.Sequence = Sequence;
		Header.bMarker = bMarker;
		int32 Index = 0;
		Out.Append(FStarhermitVoiceCodecs::EncodeFrame(Header, Pcm.GetData(), Index));
		return Out;
	}

	FString CountText(const TArray<FString>& Lines, const TCHAR* Fragment, int32* OutCount = nullptr)
	{
		int32 Count = 0;
		FString Last;
		for (const FString& L : Lines)
			if (L.Contains(Fragment, ESearchCase::CaseSensitive)) { ++Count; Last = L; }
		if (OutCount) *OutCount = Count;
		return Last;
	}
}

TEST(VoiceConnection, AsksForProtocolTwoWithTheRoom)
{
	FVoiceHarness H;
	H.Connect();
	CHECK_EQ(H.Sockets->Last().Url, FString(TEXT("wss://api.test/ws/v1/voice?roomId=")) + Room + TEXT("&proto=2&ticket=t"));
	FVoiceHarness V1(EStarhermitVoiceProtocol::V1);
	V1.Connect();
	CHECK(!V1.Sockets->Last().Url.Contains(TEXT("proto=")));
}

TEST(VoiceConnection, DecodesRelayEvents)
{
	FVoiceHarness H;
	H.Connect();
	int32 Roster = 0, Joined = 0, Away = 0, Mute = 0, Unknown = 0;
	FString JoinedUser;
	H.Voice->OnRoster.AddLambda([&](const FStarhermitVoiceRosterEvent& E) { Roster = E.Participants.Num(); });
	H.Voice->OnParticipantJoined.AddLambda([&](const FStarhermitVoiceParticipantJoinedEvent& E) { ++Joined; JoinedUser = E.UserId; CHECK(E.bServerMuted); });
	H.Voice->OnParticipantAway.AddLambda([&](const FStarhermitVoiceParticipantEvent&) { ++Away; });
	H.Voice->OnMuteChanged.AddLambda([&](const FStarhermitVoiceMuteChangedEvent& E) { Mute += E.bMuted ? 1 : 0; });
	H.Voice->OnUnknownEvent.AddLambda([&](const FString& Name, const FStarhermitJsonValue& Data) { ++Unknown; CHECK_EQ(Name, TEXT("voice.future")); CHECK_EQ(Data[TEXT("x")].AsInt32(), 1); });
	H.Event(TEXT("{\"event\":\"voice.roster\",\"data\":{\"roomId\":\"r\",\"participants\":[{\"userId\":\"a\",\"muted\":false,\"serverMuted\":false},{\"userId\":\"b\",\"muted\":true,\"serverMuted\":false}]}}"));
	H.Event(TEXT("{\"event\":\"voice.participant_joined\",\"data\":{\"roomId\":\"r\",\"userId\":\"c\",\"muted\":false,\"serverMuted\":true}}"));
	H.Event(TEXT("{\"event\":\"voice.participant_away\",\"data\":{\"roomId\":\"r\",\"userId\":\"c\"}}"));
	H.Event(TEXT("{\"event\":\"voice.mute_changed\",\"data\":{\"roomId\":\"r\",\"userId\":\"c\",\"muted\":true}}"));
	H.Event(TEXT("{\"event\":\"voice.future\",\"data\":{\"x\":1}}"));
	CHECK_EQ(Roster, 2);
	CHECK_EQ(Joined, 1);
	CHECK_EQ(JoinedUser, TEXT("c"));
	CHECK_EQ(Away, 1);
	CHECK_EQ(Mute, 1);
	CHECK_EQ(Unknown, 1);
}

TEST(VoiceConnection, ControlFramesMatchTheRelaysShapes)
{
	FVoiceHarness H;
	FFakeSocket& Socket = H.Connect();
	H.Voice->SetMuted(true);
	H.Voice->SetDeafened(true);
	H.Voice->SetSpeaking(false);
	H.Voice->SetMinimumReceiveCodec(2);
	FStarhermitJsonValue Payload;
	FStarhermitJsonValue::Parse(TEXT("{\"sdp\":\"x\"}"), Payload);
	H.Voice->SendRtc(Peer, Payload);
	REQUIRE(Socket.SentText.Num() == 5);
	CHECK_EQ(Socket.SentText[0], TEXT("{\"type\":\"mute\",\"muted\":true}"));
	CHECK_EQ(Socket.SentText[1], TEXT("{\"type\":\"deafen\",\"deafened\":true}"));
	CHECK_EQ(Socket.SentText[2], TEXT("{\"type\":\"speaking\",\"speaking\":false}"));
	CHECK_EQ(Socket.SentText[3], TEXT("{\"type\":\"receive\",\"minCodec\":2}"));
	CHECK_EQ(Socket.SentText[4], FString(TEXT("{\"type\":\"rtc\",\"to\":\"")) + Peer + TEXT("\",\"payload\":{\"sdp\":\"x\"}}"));
}

TEST(VoiceConnection, SilenceIsNotSentAndSpeechStartsWithMarkedPreRoll)
{
	FVoiceHarness H;
	FFakeSocket& Socket = H.Connect();
	for (int I = 0; I < 5; ++I) H.Voice->SubmitCapturedFrame(Silence().GetData());
	CHECK_EQ(Socket.SentBinary.Num(), 0);
	H.Voice->SubmitCapturedFrame(Tone(8000).GetData());
	REQUIRE(Socket.SentBinary.Num() == 2);
	FStarhermitVoiceFrameHeader First, Second;
	const uint8* Payload;
	int32 Size;
	REQUIRE(FStarhermitVoiceCodecs::ParseFrame(Socket.SentBinary[0].GetData(), Socket.SentBinary[0].Num(), First, Payload, Size));
	REQUIRE(FStarhermitVoiceCodecs::ParseFrame(Socket.SentBinary[1].GetData(), Socket.SentBinary[1].Num(), Second, Payload, Size));
	CHECK(First.bMarker);
	CHECK(!Second.bMarker);
	CHECK_EQ(First.Sequence, 0);
	CHECK_EQ(Second.Sequence, 1);
	CHECK(First.Codec == EStarhermitVoiceCodec::Ulaw16); // the ladder starts at codec 1
	// Speech holds for 300 ms (15 frames) after the last loud frame, then stops.
	for (int I = 0; I < 20; ++I) H.Voice->SubmitCapturedFrame(Silence().GetData());
	CHECK_EQ(Socket.SentBinary.Num(), 2 + 15);
}

TEST(VoiceConnection, VersionOneSendsRawPcm)
{
	FVoiceHarness H(EStarhermitVoiceProtocol::V1);
	FFakeSocket& Socket = H.Connect();
	H.Voice->SubmitCapturedFrame(Silence().GetData());
	REQUIRE(Socket.SentBinary.Num() == 1);
	CHECK_EQ(Socket.SentBinary[0].Num(), 640);
}

TEST(VoiceConnection, ReceivedFramesAreDecodedAttributedAndBuffered)
{
	FVoiceHarness H;
	FFakeSocket& Socket = H.Connect();
	FString From;
	int32 Frames = 0;
	H.Voice->OnAudioReceived.AddLambda([&](const FString& Sender, const FStarhermitVoiceFrameHeader& Header, const TArray<int16>& Pcm) { From = Sender; ++Frames; CHECK_EQ(Pcm.Num(), 320); });
	for (uint16 Seq = 0; Seq < 3; ++Seq)
	{
		Socket.ServerBinary(Downlink(Peer, EStarhermitVoiceCodec::Adpcm16, Seq, Seq == 0, Tone(6000, Seq * 320)));
		H.Scheduler->Now += 0.02;
	}
	CHECK_EQ(Frames, 3);
	CHECK_EQ(From, Peer);
	TArray<int16> Out;
	CHECK(H.Voice->PullPlayout(Peer, Out)); // 40 ms target reached at a marked frame
	CHECK_EQ(H.Voice->GetSenders().Num(), 1);
	Socket.ServerBinary(TArray<uint8>{1, 2, 3}); // too short to attribute: dropped
	CHECK_EQ(Frames, 3);
}

TEST(VoiceConnection, PingsAndTreatsSilenceAsDead)
{
	FVoiceHarness H;
	H.Connect();
	H.Event(TEXT("{\"event\":\"voice.session\",\"data\":{\"proto\":2,\"frameMs\":20,\"codecs\":[0,1,2,3],\"graceSeconds\":30,\"pingIntervalMs\":2000,\"udp\":null}}"));
	REQUIRE(H.Voice->GetSession().IsSet());
	H.Scheduler->Advance(2.01);
	FString Ping = CountText(H.Sockets->Last().SentText, TEXT("\"ping\""));
	CHECK_EQ(Ping, TEXT("{\"type\":\"ping\",\"id\":1}"));
	H.Event(TEXT("{\"event\":\"voice.pong\",\"data\":{\"id\":1}}"));
	CHECK(H.Voice->IsConnected());
	// Nothing heard for more than 6 s: the socket is reopened.
	H.Scheduler->Advance(8.0);
	CHECK(H.Voice->GetState() == EStarhermitConnectionState::Reconnecting || H.Sockets->Sockets.Num() == 2);
}

TEST(VoiceConnection, ReconnectScheduleThenGiveUpAndRejoin)
{
	FVoiceHarness H;
	H.Connect();
	int32 Errors = 0;
	H.Voice->OnError.AddLambda([&](const FStarhermitError&) { ++Errors; });
	H.Sockets->Last().ServerClose(1006, TEXT(""), false);
	const double Expected[] = {0.5, 1.0, 2.0, 4.0, 8.0, 15.0, 15.0};
	for (int Attempt = 0; Attempt < 7; ++Attempt)
	{
		CHECK(std::fabs(H.Scheduler->LastDelay - Expected[Attempt]) < 1e-9);
		H.Scheduler->Advance(Expected[Attempt] + 0.001);
		H.Sockets->Last().FailConnection(TEXT("refused"));
	}
	CHECK(H.Voice->GetState() == EStarhermitConnectionState::Faulted);
	CHECK(Errors >= 1);
	int32 Rejoins = 0;
	for (const auto& Sent : H.Transport->Sent) if (Sent.Url.Contains(TEXT("/join"))) ++Rejoins;
	CHECK(Rejoins >= 1);
}

TEST(VoiceConnection, MuteIsRestatedOnReconnect)
{
	FVoiceHarness H;
	H.Connect();
	H.Voice->SetMuted(true);
	H.Sockets->Last().ServerClose(1006, TEXT(""), false);
	H.Scheduler->Advance(0.6);
	H.Sockets->Last().AcceptConnection();
	REQUIRE(H.Sockets->Sockets.Num() == 2);
	CHECK(H.Sockets->Last().SentText.Contains(TEXT("{\"type\":\"mute\",\"muted\":true}")));
}

TEST(VoiceConnection, UdpTransportProbesSwitchesAndFallsBack)
{
	FVoiceHarness H;
	FFakeSocket& Socket = H.Connect();
	uint8 Key[32];
	for (int I = 0; I < 32; ++I) Key[I] = static_cast<uint8>(100 + I);
	const uint8 Id[8] = {8, 7, 6, 5, 4, 3, 2, 1};
	const FString Session = FString(TEXT("{\"event\":\"voice.session\",\"data\":{\"proto\":2,\"frameMs\":20,\"codecs\":[0,1,2,3],\"graceSeconds\":30,\"pingIntervalMs\":2000,\"udp\":{\"host\":\"voice.test\",\"port\":3479,\"connectionId\":\"")) +
		FStarhermitText::Base64Encode(Id, 8) + TEXT("\",\"key\":\"") + FStarhermitText::Base64Encode(Key, 32) + TEXT("\"}}}");
	bool bUdp = false;
	H.Voice->OnTransportChanged.AddLambda([&](bool b) { bUdp = b; });
	H.Event(Session);
	REQUIRE(H.Udp->Socket.IsValid());
	CHECK_EQ(H.Udp->Host, TEXT("voice.test"));
	CHECK_EQ(H.Udp->Port, 3479);
	REQUIRE(H.Udp->Socket->Sent.Num() == 1);
	const TArray<uint8>& Ping = H.Udp->Socket->Sent[0];
	CHECK_EQ(Ping[0], FStarhermitVoiceUdpDatagram::ClientPing);

	// Play the relay: open the client's ping, answer with a pong sealed in the relay direction.
	FStarhermitAes256Gcm Aes(Key);
	TArray<uint8> PingPlain;
	REQUIRE(FStarhermitVoiceUdpDatagram::Open(Aes, Ping.GetData(), Ping.Num(), FStarhermitVoiceUdpDatagram::ClientToRelay, PingPlain));
	H.Udp->Socket->Deliver(FStarhermitVoiceUdpDatagram::Seal(Aes, FStarhermitVoiceUdpDatagram::RelayPong, Id, 1, FStarhermitVoiceUdpDatagram::RelayToClient, PingPlain.GetData(), PingPlain.Num()));
	CHECK(bUdp);
	CHECK(H.Voice->IsUsingUdp());
	CHECK(Socket.SentText.Last().Equals(TEXT("{\"type\":\"transport\",\"udp\":true}"), ESearchCase::CaseSensitive));

	// Audio now goes over UDP, as authenticated client audio datagrams.
	H.Voice->SendFrame(Tone(5000).GetData(), true);
	CHECK_EQ(Socket.SentBinary.Num(), 0);
	CHECK_EQ(H.Udp->Socket->Sent.Last()[0], FStarhermitVoiceUdpDatagram::ClientAudio);

	// Downlink audio over UDP reaches the same handler.
	int32 Heard = 0;
	H.Voice->OnAudioReceived.AddLambda([&](const FString&, const FStarhermitVoiceFrameHeader&, const TArray<int16>&) { ++Heard; });
	const TArray<uint8> Down = Downlink(Peer, EStarhermitVoiceCodec::Ulaw16, 0, true, Tone(5000));
	H.Udp->Socket->Deliver(FStarhermitVoiceUdpDatagram::Seal(Aes, FStarhermitVoiceUdpDatagram::RelayAudio, Id, 2, FStarhermitVoiceUdpDatagram::RelayToClient, Down.GetData(), Down.Num()));
	CHECK_EQ(Heard, 1);
	// A forged datagram (wrong key) is ignored.
	uint8 Other[32] = {0};
	FStarhermitAes256Gcm Wrong(Other);
	H.Udp->Socket->Deliver(FStarhermitVoiceUdpDatagram::Seal(Wrong, FStarhermitVoiceUdpDatagram::RelayAudio, Id, 3, FStarhermitVoiceUdpDatagram::RelayToClient, Down.GetData(), Down.Num()));
	CHECK_EQ(Heard, 1);

	// No pong for 3 s: back to the WebSocket.
	H.Scheduler->Advance(4.2); // probes every second; the one after 3 s of silence switches back
	CHECK(!bUdp);
	CHECK(Socket.SentText.Contains(TEXT("{\"type\":\"transport\",\"udp\":false}")));
}

// ---------------------------------------------------------------------------------------------

TEST(VoiceProcessing, QualityLadderStepsDownAtMostEveryTwoSecondsAndUpAfterTen)
{
	FStarhermitVoiceQualityLadder Ladder;
	CHECK(Ladder.GetCodec() == EStarhermitVoiceCodec::Ulaw16);
	Ladder.OnUplinkReport(90, 10, 0.0);
	CHECK(Ladder.GetCodec() == EStarhermitVoiceCodec::Adpcm16);
	Ladder.OnUplinkReport(90, 10, 1.0);
	CHECK(Ladder.GetCodec() == EStarhermitVoiceCodec::Adpcm16);
	Ladder.OnUplinkReport(90, 10, 2.5);
	CHECK(Ladder.GetCodec() == EStarhermitVoiceCodec::Adpcm8);
	Ladder.OnUplinkReport(99, 1, 3.0); // 1%: not congestion
	Ladder.Tick(12.0);
	CHECK(Ladder.GetCodec() == EStarhermitVoiceCodec::Adpcm8);
	Ladder.Tick(12.6);
	CHECK(Ladder.GetCodec() == EStarhermitVoiceCodec::Adpcm16);
	Ladder.Tick(22.7);
	CHECK(Ladder.GetCodec() == EStarhermitVoiceCodec::Ulaw16);
	Ladder.Tick(100);
	CHECK(Ladder.GetCodec() == EStarhermitVoiceCodec::Ulaw16); // never codec 0
	Ladder.OnRoundTrip(0.05, 101);
	Ladder.OnRoundTrip(0.30, 104);
	CHECK(Ladder.GetCodec() == EStarhermitVoiceCodec::Adpcm16);
}

TEST(VoiceProcessing, JitterBufferStartsAtTargetAndConceals)
{
	FStarhermitVoiceJitterBuffer Buffer;
	TArray<int16> Frame;
	Frame.Init(1000, 320);
	TArray<int16> Out;
	CHECK(Buffer.Push(10, true, Frame, 1.00));
	CHECK(!Buffer.Pull(Out)); // 1 frame < 40 ms target
	CHECK(Buffer.Push(11, false, Frame, 1.02));
	CHECK(Buffer.Pull(Out));
	CHECK_EQ(Out[0], 1000);
	CHECK(Buffer.Pull(Out)); // seq 11
	// 12 lost: concealed at 0.6 then 0.3 of the last frame.
	CHECK(Buffer.Push(14, false, Frame, 1.08));
	CHECK(Buffer.Pull(Out));
	CHECK_EQ(Out[0], 600);
	CHECK(Buffer.Pull(Out));
	CHECK_EQ(Out[0], 300);
	CHECK(Buffer.Pull(Out));
	CHECK_EQ(Out[0], 1000); // 14
	CHECK(!Buffer.Push(12, false, Frame, 1.2)); // too late now
	CHECK(Buffer.GetTargetMs() >= 40.0 && Buffer.GetTargetMs() <= 200.0);
}

TEST(VoiceProcessing, ReceiveMonitorRaisesFloorOnLossAndLowersWhenClean)
{
	FStarhermitVoiceReceiveMonitor Monitor;
	int32 MinCodec = -1;
	uint16 Seq = 0;
	for (int I = 0; I < 100; ++I) { Monitor.OnFrame(TEXT("a"), Seq, I * 0.05); Seq += (I % 5 == 0) ? 2 : 1; }
	CHECK(Monitor.Evaluate(5.1, MinCodec));
	CHECK_EQ(MinCodec, 1);
	for (int I = 0; I < 400; ++I) Monitor.OnFrame(TEXT("a"), Seq++, 5.1 + I * 0.05);
	CHECK(!Monitor.Evaluate(10.2, MinCodec));
	CHECK(!Monitor.Evaluate(15.3, MinCodec));
	CHECK(Monitor.Evaluate(21.0, MinCodec));
	CHECK_EQ(MinCodec, 0);
}
