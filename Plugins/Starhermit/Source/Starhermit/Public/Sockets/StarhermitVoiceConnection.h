// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Generated/StarhermitModels.h"
#include "Sockets/StarhermitConnection.h"
#include "Voice/StarhermitVoiceCodec.h"
#include "Voice/StarhermitVoiceProcessing.h"
#include "Voice/StarhermitVoiceUdp.h"

/** Which voice wire protocol a connection asks for. */
enum class EStarhermitVoiceProtocol : uint8
{
	/** Raw 16 kHz PCM frames, no keepalive. */
	V1 = 1,
	/** spec/voice-protocol.html: codecs, keepalive, held seats, adaptation, optional UDP. */
	V2 = 2
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitVoiceRoster, const FStarhermitVoiceRosterEvent&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitVoiceParticipantJoined, const FStarhermitVoiceParticipantJoinedEvent&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitVoiceParticipant, const FStarhermitVoiceParticipantEvent&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitVoiceMuteChanged, const FStarhermitVoiceMuteChangedEvent&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitVoiceDeafened, const FStarhermitVoiceDeafenedEvent&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitVoiceSpeaking, const FStarhermitVoiceSpeakingEvent&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitVoiceRtc, const FStarhermitVoiceRtcEvent&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitVoiceSession, const FStarhermitVoiceSessionEvent&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitVoiceUplink, const FStarhermitVoiceUplinkEvent&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitVoiceUnknownEvent, const FString& /* Event */, const FStarhermitJsonValue& /* Data */);
/** Sender user id, the frame's header, and its decoded 320 samples at 16 kHz. */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnStarhermitVoiceAudio, const FString&, const FStarhermitVoiceFrameHeader&, const TArray<int16>&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitVoiceTransportChanged, bool /* bUdp */);

/**
 * The voice relay socket (ws/v1/voice?roomId=...&proto=2). Join the room over REST first
 * (Voice().JoinRoom or JoinOrCreateRoom); this socket carries the audio and the room's live events.
 *
 * With protocol v2 (the default) it does everything spec/voice-protocol.html expects of a client:
 * silence is not sent (voice activity detection with pre-roll), the sender walks the codec ladder on
 * congestion signals, received frames go through per-sender jitter buffers with concealment, the
 * minimum delivered codec adapts to what this listener receives, the socket pings and treats 6 s of
 * silence as dead, reconnects at 0.5, 1, 2, 4, 8, 15, 15 s (rejoining the room over REST when the held
 * seat has lapsed), restates mute on every connect, and moves audio onto the authenticated UDP
 * transport when the relay offers it and Options.UdpSocketFactory is set.
 *
 * Muting changes server state (other participants stop receiving you), not local playback.
 */
class STARHERMIT_API FStarhermitVoiceConnection : public FStarhermitConnection
{
public:
	FStarhermitVoiceConnection(
		TSharedRef<FStarhermitRestClient> InRest,
		TSharedRef<IStarhermitWebSocketFactory> InFactory,
		const FString& InRoomId,
		EStarhermitVoiceProtocol InProtocol = EStarhermitVoiceProtocol::V2);
	virtual ~FStarhermitVoiceConnection() override;

	const FString& GetRoomId() const { return RoomId; }
	EStarhermitVoiceProtocol GetProtocol() const { return Protocol; }

	/**
	 * Hands the connection one captured 20 ms frame (320 samples, 16 kHz mono). v2 decides whether to
	 * send it (silence is not sent), with which codec, and over which transport; v1 sends raw PCM.
	 * Returns false when the frame could not be queued.
	 */
	bool SubmitCapturedFrame(const int16* Samples320);

	/** Sends one frame as given, bypassing voice activity detection (v2: encoded with the current codec). */
	bool SendFrame(const int16* Samples320, bool bMarker);

	/** Your own mute. Persisted server-side and restated on every reconnect. */
	bool SetMuted(bool bMuted);
	/** Stop (or resume) receiving audio; enforced by the relay, so it saves bandwidth too. */
	bool SetDeafened(bool bDeafened);
	/** A transient talking hint for other clients' UI; rate limited server-side. */
	bool SetSpeaking(bool bSpeaking);
	/** Directed WebRTC signaling to another participant of the room. */
	bool SendRtc(const FString& ToUserId, const FStarhermitJsonValue& Payload);

	/** v2: ask the relay for nothing richer than this codec (0..3). Normally managed automatically. */
	bool SetMinimumReceiveCodec(int32 MinCodec);

	/** When true (default) the receive monitor adjusts the minimum codec on its own. */
	bool bAdaptReceiveCodec = true;

	/**
	 * Takes the next 20 ms of Sender's audio from its jitter buffer (concealment applied). Call once per
	 * 20 ms of playback per sender. Returns false while that sender is silent.
	 */
	bool PullPlayout(const FString& SenderUserId, TArray<int16>& OutSamples320);

	/** Senders with a jitter buffer (anyone heard since connecting). */
	TArray<FString> GetSenders() const;

	EStarhermitVoiceCodec GetSendCodec() const { return Ladder.GetCodec(); }
	bool IsUsingUdp() const { return bUdpUp; }
	bool IsMuted() const { return bMuted; }
	/** The last voice.session (v2). */
	const TOptional<FStarhermitVoiceSessionEvent>& GetSession() const { return Session; }

	FOnStarhermitVoiceRoster OnRoster;
	FOnStarhermitVoiceParticipantJoined OnParticipantJoined;
	FOnStarhermitVoiceParticipant OnParticipantLeft;
	/** v2: a participant's connection dropped; their seat is held for the grace period. */
	FOnStarhermitVoiceParticipant OnParticipantAway;
	FOnStarhermitVoiceMuteChanged OnMuteChanged;
	FOnStarhermitVoiceDeafened OnDeafened;
	FOnStarhermitVoiceSpeaking OnSpeaking;
	FOnStarhermitVoiceRtc OnRtc;
	FOnStarhermitVoiceSession OnSession;
	FOnStarhermitVoiceUplink OnUplink;
	FOnStarhermitVoiceUnknownEvent OnUnknownEvent;
	/** Every received frame, decoded, before the jitter buffer. */
	FOnStarhermitVoiceAudio OnAudioReceived;
	FOnStarhermitVoiceTransportChanged OnTransportChanged;

	/** Seconds without hearing anything after which a v2 socket is treated as dead. */
	static constexpr double DeadAfterSeconds = 6.0;

protected:
	virtual FString GetPath() const override { return TEXT("voice"); }
	virtual void BuildQuery(TArray<TPair<FString, FString>>& Query) const override;
	virtual void HandleText(const FString& Text) override;
	virtual void HandleBinary(const TArray<uint8>& Bytes) override;
	virtual void OnOpened(bool bReconnect) override;
	virtual bool GetReconnectDelay(int32 Attempt, double& OutSeconds) override;
	virtual void OnReconnectRefused(const FStarhermitError& Error) override;

private:
	bool SendControl(const FString& Type, TFunction<void(FStarhermitJsonWriter&)> Members);
	bool SendEncoded(const int16* Samples320, bool bMarker);
	void HandleDownlink(const uint8* Data, int32 Size);
	void HandleSession(const FStarhermitVoiceSessionEvent& Event);
	void StartKeepalive();
	void Keepalive(uint64 Generation);
	void StopUdp();
	void UdpTick(uint64 Generation);
	void HandleUdpDatagram(const TArray<uint8>& Datagram);
	void RejoinRoom();
	double Now() const;

	FString RoomId;
	EStarhermitVoiceProtocol Protocol;
	bool bMuted = false;
	bool bDeafened = false;
	int32 RequestedMinCodec = 0;

	uint16 SendSequence = 0;
	int32 AdpcmIndex = 0;
	FStarhermitVoiceActivityDetector Vad;
	FStarhermitVoiceQualityLadder Ladder;
	FStarhermitVoiceReceiveMonitor Monitor;
	TMap<FString, TSharedPtr<FStarhermitVoiceJitterBuffer>> Buffers;
	TOptional<FStarhermitVoiceSessionEvent> Session;

	uint64 KeepaliveGeneration = 0;
	uint64 KeepaliveTimer = 0;
	int64 NextPingId = 0;
	TMap<int64, double> PingsInFlight;

	TSharedPtr<FStarhermitVoiceUdpSession> Udp;
	TSharedPtr<IStarhermitUdpSocket> UdpSocket;
	uint64 UdpGeneration = 0;
	uint64 UdpTimer = 0;
	bool bUdpUp = false;
	double LastUdpPong = -1;
	uint64 UdpPingCounter = 0;
	bool bRejoinInFlight = false;
};
