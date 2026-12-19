// Protocol tests for the chat, games, realtime, relay and game-upload sockets: URL and query, every
// inbound frame decoded into its delegate (payloads shaped like the backend writes them), the
// unknown-frame fallback, and outbound frames byte for byte.
#include "TestFramework.h"
#include "Fakes.h"

#include "Core/StarhermitRestClient.h"
#include "Sockets/StarhermitChatConnection.h"
#include "Sockets/StarhermitGameConnection.h"
#include "Sockets/StarhermitGameUploadConnection.h"
#include "Sockets/StarhermitRealtimeConnection.h"
#include "Sockets/StarhermitRelayConnection.h"

namespace
{
	const TCHAR* SessionGuid = TEXT("5f0c2a61-9a43-4c1e-8f43-0d1f6c7b2a10");
	const TCHAR* RoomGuid = TEXT("aaaaaaaa-0000-0000-0000-000000000001");
	const TCHAR* PeerGuid = TEXT("00112233-4455-6677-8899-aabbccddeeff");

	struct FProtocolHarness
	{
		TSharedRef<FFakeTransport> Transport = MakeShared<FFakeTransport>();
		TSharedRef<FFakeScheduler> Scheduler = MakeShared<FFakeScheduler>();
		TSharedRef<FFakeSocketFactory> Sockets = MakeShared<FFakeSocketFactory>();
		TSharedPtr<FStarhermitScopedCredentials> Credentials;
		TSharedPtr<FStarhermitRestClient> Rest;

		FProtocolHarness()
		{
			FStarhermitOptions Options;
			Options.ApiBaseUrl = TEXT("https://api.test/api/v1/");
			Options.Transport = Transport;
			Options.Scheduler = Scheduler;
			auto Sessions = MakeShared<FStarhermitSessionManager>(MakeShared<FStarhermitMemoryTokenStore>(), Scheduler, 60.0);
			Sessions->Set(FStarhermitSession(MakeJwt(TEXT("{\"sub\":\"u\",\"exp\":4102444800}")), TEXT("r")));
			Credentials = MakeShared<FStarhermitScopedCredentials>().ToSharedPtr();
			Rest = MakeShared<FStarhermitRestClient>(Options, Sessions, Credentials.ToSharedRef()).ToSharedPtr();
			Transport->Route(TEXT("connection-tickets"), FFakeReply::Json(200, TEXT("{\"ticket\":\"tkt\",\"expiresIn\":30}")));
		}

		FFakeSocket& Socket() { return Sockets->Last(); }

		/** Index of the first request whose URL contains Fragment, or -1. */
		int32 RequestIndex(const FString& Fragment) const
		{
			for (int32 I = 0; I < Transport->Sent.Num(); ++I)
				if (Transport->Sent[I].Url.Contains(Fragment, ESearchCase::CaseSensitive)) return I;
			return -1;
		}
	};

	FStarhermitJsonValue Json(const FString& Text)
	{
		FStarhermitJsonValue Value;
		FStarhermitJsonValue::Parse(Text, Value);
		return Value;
	}

	TArray<uint8> Bytes(std::initializer_list<uint8> Items) { return TArray<uint8>(Items); }
}

// ---------------------------------------------------------------------------------------------
// Chat
// ---------------------------------------------------------------------------------------------

TEST(ChatSocket, ConnectsToChatWithTicketOnly)
{
	FProtocolHarness H;
	auto Chat = MakeShared<FStarhermitChatConnection>(H.Rest.ToSharedRef(), H.Sockets);
	Chat->Connect();
	CHECK_EQ(H.Socket().Url, TEXT("wss://api.test/ws/v1/chat?ticket=tkt"));
}

TEST(ChatSocket, DecodesGuildAndCrewEvents)
{
	FProtocolHarness H;
	auto Chat = MakeShared<FStarhermitChatConnection>(H.Rest.ToSharedRef(), H.Sockets);
	Chat->Connect();
	H.Socket().AcceptConnection();
	FStarhermitGuildInvite Invite;
	FStarhermitGuildMembershipEvent Joined, Left;
	FString Updated, Deleted, Crew;
	FStarhermitCrewBillingStoppedEvent Stopped;
	int32 Unknown = 0;
	Chat->OnGuildInviteReceived.AddLambda([&](const FStarhermitGuildInvite& I) { Invite = I; });
	Chat->OnGuildMemberJoined.AddLambda([&](const FStarhermitGuildMembershipEvent& E) { Joined = E; });
	Chat->OnGuildMemberLeft.AddLambda([&](const FStarhermitGuildMembershipEvent& E) { Left = E; });
	Chat->OnGuildUpdated.AddLambda([&](const FString& G) { Updated = G; });
	Chat->OnGuildDeleted.AddLambda([&](const FString& G) { Deleted = G; });
	Chat->OnCrewUpdated.AddLambda([&](const FString& C) { Crew = C; });
	Chat->OnCrewBillingStopped.AddLambda([&](const FStarhermitCrewBillingStoppedEvent& E) { Stopped = E; });
	Chat->OnUnknownFrame.AddLambda([&](const FString&, const FStarhermitJsonValue&) { ++Unknown; });

	H.Socket().ServerText(TEXT("{\"type\":\"guild_invite\",\"payload\":{\"id\":\"i1\",\"guild\":{\"id\":\"g1\",\"name\":\"Owls\",\"tag\":null,\"memberCount\":4},"
		"\"from\":{\"userId\":\"u1\",\"displayName\":\"Al\"},\"createdAt\":\"2026-12-01T12:00:00Z\"}}"));
	H.Socket().ServerText(TEXT("{\"type\":\"guild_member_joined\",\"payload\":{\"guildId\":\"g1\",\"userId\":\"u2\"}}"));
	H.Socket().ServerText(TEXT("{\"type\":\"guild_member_left\",\"payload\":{\"guildId\":\"g1\",\"userId\":\"u3\",\"reason\":\"kicked\"}}"));
	H.Socket().ServerText(TEXT("{\"type\":\"guild_updated\",\"payload\":{\"guildId\":\"g1\"}}"));
	H.Socket().ServerText(TEXT("{\"type\":\"guild_deleted\",\"payload\":{\"guildId\":\"g2\"}}"));
	H.Socket().ServerText(TEXT("{\"type\":\"crew_updated\",\"payload\":{\"crewId\":\"c1\"}}"));
	H.Socket().ServerText(TEXT("{\"type\":\"crew_billing_stopped\",\"payload\":{\"crewId\":\"c1\",\"sessionId\":\"s1\",\"reason\":\"balance\"}}"));
	CHECK_EQ(Invite.Guild.Name, TEXT("Owls"));
	CHECK_EQ(Invite.From.DisplayName, TEXT("Al"));
	CHECK_EQ(Joined.UserId, TEXT("u2"));
	CHECK(Joined.Reason.IsEmpty());
	CHECK_EQ(Left.Reason, TEXT("kicked"));
	CHECK_EQ(Updated, TEXT("g1"));
	CHECK_EQ(Deleted, TEXT("g2"));
	CHECK_EQ(Crew, TEXT("c1"));
	CHECK_EQ(Stopped.Reason, TEXT("balance"));
	CHECK_EQ(Unknown, 0);
}

TEST(ChatSocket, DecodesMessageEvents)
{
	FProtocolHarness H;
	auto Chat = MakeShared<FStarhermitChatConnection>(H.Rest.ToSharedRef(), H.Sockets);
	Chat->Connect();
	H.Socket().AcceptConnection();

	TArray<FString> Seen;
	FStarhermitChatMessage Last;
	Chat->OnMessageReceived.AddLambda([&](const FStarhermitChatMessage& M) { Seen.Add(TEXT("new")); Last = M; });
	Chat->OnMessageUpdated.AddLambda([&](const FStarhermitChatMessage& M) { Seen.Add(TEXT("upd")); Last = M; });
	Chat->OnMessageDeleted.AddLambda([&](const FStarhermitChatMessage& M) { Seen.Add(TEXT("del")); Last = M; });

	H.Socket().ServerText(TEXT("{\"type\":\"new_message\",\"payload\":{\"id\":\"m1\",\"conversationId\":\"c1\",\"senderId\":\"u2\",\"senderUsername\":\"bo\","
		"\"content\":\"bo left the room\",\"kind\":\"system_leave\",\"metadata\":{\"actorUsername\":\"bo\"},\"sentAt\":\"2026-10-26T12:00:00Z\",\"editedAt\":null,\"isDeleted\":false}}"));
	CHECK_EQ(Last.Id, TEXT("m1"));
	CHECK_EQ(Last.ConversationId, TEXT("c1"));
	CHECK_EQ(Last.Kind, TEXT("system_leave"));
	CHECK_EQ(Last.Metadata.FindRef(TEXT("actorUsername")), TEXT("bo"));
	CHECK(Last.SentAt == FDateTime(2026, 10, 26, 12, 0, 0));

	H.Socket().ServerText(TEXT("{\"type\":\"message_updated\",\"payload\":{\"id\":\"m2\",\"content\":\"edited\",\"kind\":\"text\",\"editedAt\":\"2026-10-26T12:01:00Z\",\"isDeleted\":false}}"));
	CHECK_EQ(Last.Content, TEXT("edited"));
	H.Socket().ServerText(TEXT("{\"type\":\"message_deleted\",\"payload\":{\"id\":\"m3\",\"content\":null,\"kind\":\"text\",\"metadata\":null,\"isDeleted\":true}}"));
	CHECK(Last.bIsDeleted);
	CHECK(Last.Content.IsEmpty());

	REQUIRE(Seen.Num() == 3);
	CHECK_EQ(Seen[0], TEXT("new"));
	CHECK_EQ(Seen[1], TEXT("upd"));
	CHECK_EQ(Seen[2], TEXT("del"));
}

TEST(ChatSocket, DecodesConversationAndMembershipEvents)
{
	FProtocolHarness H;
	auto Chat = MakeShared<FStarhermitChatConnection>(H.Rest.ToSharedRef(), H.Sockets);
	Chat->Connect();
	H.Socket().AcceptConnection();

	TArray<FString> Seen;
	FStarhermitChatConversation Conversation;
	auto Capture = [&](const TCHAR* Tag) { return [&, Tag](const FStarhermitChatConversation& C) { Seen.Add(Tag); Conversation = C; }; };
	Chat->OnConversationCreated.AddLambda(Capture(TEXT("created")));
	Chat->OnConversationRenamed.AddLambda(Capture(TEXT("renamed")));
	Chat->OnParticipantsAdded.AddLambda(Capture(TEXT("added")));
	FStarhermitChatParticipantRemovedEvent Removed;
	Chat->OnParticipantRemoved.AddLambda([&](const FStarhermitChatParticipantRemovedEvent& E) { Seen.Add(TEXT("removed")); Removed = E; });
	FStarhermitChatConversationReadEvent Read;
	Chat->OnConversationRead.AddLambda([&](const FStarhermitChatConversationReadEvent& E) { Seen.Add(TEXT("read")); Read = E; });

	const FString Convo = TEXT("{\"id\":\"c1\",\"type\":\"group\",\"name\":\"Raid\",\"createdByUserId\":\"u1\",\"joinPolicy\":\"open\",\"createdAt\":\"2026-10-26T12:00:00Z\","
		"\"participants\":[{\"userId\":\"u1\",\"username\":\"al\"},{\"userId\":\"u2\",\"username\":\"bo\"}],\"otherParticipant\":null,\"unreadCount\":3}");
	H.Socket().ServerText(FString(TEXT("{\"type\":\"conversation_created\",\"payload\":")) + Convo + TEXT("}"));
	CHECK_EQ(Conversation.Name, TEXT("Raid"));
	CHECK_EQ(Conversation.Participants.Num(), 2);
	CHECK_EQ(Conversation.UnreadCount, 3);
	CHECK(!Conversation.OtherParticipant.IsSet());
	H.Socket().ServerText(FString(TEXT("{\"type\":\"conversation_renamed\",\"payload\":")) + Convo + TEXT("}"));
	H.Socket().ServerText(FString(TEXT("{\"type\":\"participants_added\",\"payload\":")) + Convo + TEXT("}"));
	H.Socket().ServerText(TEXT("{\"type\":\"participant_removed\",\"payload\":{\"conversationId\":\"c1\",\"userId\":\"u2\"}}"));
	CHECK_EQ(Removed.ConversationId, TEXT("c1"));
	CHECK_EQ(Removed.UserId, TEXT("u2"));
	H.Socket().ServerText(TEXT("{\"type\":\"conversation_read\",\"payload\":{\"conversationId\":\"c9\"}}"));
	CHECK_EQ(Read.ConversationId, TEXT("c9"));

	REQUIRE(Seen.Num() == 5);
	CHECK_EQ(Seen[0], TEXT("created"));
	CHECK_EQ(Seen[1], TEXT("renamed"));
	CHECK_EQ(Seen[2], TEXT("added"));
	CHECK_EQ(Seen[3], TEXT("removed"));
	CHECK_EQ(Seen[4], TEXT("read"));
}

TEST(ChatSocket, DecodesInvites)
{
	FProtocolHarness H;
	auto Chat = MakeShared<FStarhermitChatConnection>(H.Rest.ToSharedRef(), H.Sockets);
	Chat->Connect();
	H.Socket().AcceptConnection();

	FStarhermitChatInvite Received, Responded;
	FStarhermitGamePendingInvite Game;
	Chat->OnChatInviteReceived.AddLambda([&](const FStarhermitChatInvite& I) { Received = I; });
	Chat->OnChatInviteResponded.AddLambda([&](const FStarhermitChatInvite& I) { Responded = I; });
	Chat->OnGameInviteReceived.AddLambda([&](const FStarhermitGamePendingInvite& I) { Game = I; });

	H.Socket().ServerText(TEXT("{\"type\":\"chat_invite\",\"payload\":{\"id\":\"i1\",\"conversationId\":\"c1\",\"conversationName\":\"Raid\",\"fromUserId\":\"u1\","
		"\"fromUsername\":\"al\",\"toUserId\":\"u2\",\"status\":\"pending\",\"createdAt\":\"2026-10-26T12:00:00Z\"}}"));
	CHECK_EQ(Received.Id, TEXT("i1"));
	CHECK_EQ(Received.FromUsername, TEXT("al"));
	H.Socket().ServerText(TEXT("{\"type\":\"chat_invite_responded\",\"payload\":{\"id\":\"i1\",\"status\":\"accepted\"}}"));
	CHECK_EQ(Responded.Status, TEXT("accepted"));
	H.Socket().ServerText(TEXT("{\"type\":\"game_invite\",\"payload\":{\"inviteId\":\"g1\",\"kind\":\"room\",\"gameSlug\":\"chess\",\"gameName\":\"Chess\",\"roomId\":\"r1\","
		"\"from\":{\"userId\":\"u1\",\"username\":\"al\"},\"createdAt\":\"2026-10-26T12:00:00+00:00\",\"acceptPath\":\"realtime/rooms/invites/g1/accept\","
		"\"declinePath\":\"realtime/rooms/invites/g1/decline\",\"inProgress\":true,\"sessionId\":null}}"));
	CHECK_EQ(Game.InviteId, TEXT("g1"));
	CHECK_EQ(Game.Kind, TEXT("room"));
	CHECK_EQ(Game.From.Username, TEXT("al"));
	CHECK_EQ(Game.AcceptPath, TEXT("realtime/rooms/invites/g1/accept"));
	CHECK(Game.bInProgress);
	CHECK(Game.SessionId.IsEmpty());
}

TEST(ChatSocket, UnknownFrameKeepsTypeAndJson)
{
	FProtocolHarness H;
	auto Chat = MakeShared<FStarhermitChatConnection>(H.Rest.ToSharedRef(), H.Sockets);
	Chat->Connect();
	H.Socket().AcceptConnection();
	FString Type;
	FStarhermitJsonValue Frame;
	Chat->OnUnknownFrame.AddLambda([&](const FString& T, const FStarhermitJsonValue& F) { Type = T; Frame = F; });
	int32 Errors = 0;
	Chat->OnError.AddLambda([&](const FStarhermitError&) { ++Errors; });

	H.Socket().ServerText(TEXT("{\"type\":\"voice_room_opened\",\"payload\":{\"roomId\":\"v1\"}}"));
	CHECK_EQ(Type, TEXT("voice_room_opened"));
	CHECK_EQ(Frame[TEXT("payload")][TEXT("roomId")].AsString(), TEXT("v1"));
	H.Socket().ServerText(TEXT("not json"));
	CHECK_EQ(Errors, 1);
}

TEST(ChatSocket, ReconnectAsksForResynchronization)
{
	FProtocolHarness H;
	auto Chat = MakeShared<FStarhermitChatConnection>(H.Rest.ToSharedRef(), H.Sockets);
	int32 Resyncs = 0;
	Chat->OnResynchronize.AddLambda([&]() { ++Resyncs; });
	Chat->Connect();
	H.Socket().AcceptConnection();
	CHECK_EQ(Resyncs, 0);
	H.Socket().ServerClose(1006, TEXT(""), false);
	H.Scheduler->Advance(1.0);
	H.Socket().AcceptConnection();
	CHECK_EQ(Resyncs, 1);
}

// ---------------------------------------------------------------------------------------------
// Games
// ---------------------------------------------------------------------------------------------

TEST(GameSocket, UrlCarriesSessionAndBuild)
{
	FProtocolHarness H;
	auto Game = MakeShared<FStarhermitGameConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid, false, FString(), TEXT("b-7"));
	Game->Connect();
	CHECK_EQ(H.Socket().Url, FString(TEXT("wss://api.test/ws/v1/games?sessionId=")) + SessionGuid + TEXT("&build=b-7&ticket=tkt"));

	FProtocolHarness H2;
	auto NoBuild = MakeShared<FStarhermitGameConnection>(H2.Rest.ToSharedRef(), H2.Sockets, SessionGuid);
	NoBuild->Connect();
	CHECK_EQ(H2.Socket().Url, FString(TEXT("wss://api.test/ws/v1/games?sessionId=")) + SessionGuid + TEXT("&ticket=tkt"));
}

TEST(GameSocket, DeclaresItsFrameLimitAndReportsOversizeFrames)
{
	FProtocolHarness H;
	auto Game = MakeShared<FStarhermitGameConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid, false, FString(), FString(), 1048576);
	Game->Connect();
	CHECK_EQ(H.Socket().Url, FString(TEXT("wss://api.test/ws/v1/games?sessionId=")) + SessionGuid + TEXT("&maxMessage=1048576&ticket=tkt"));
	H.Socket().AcceptConnection();
	int64 FrameBytes = 0, Limit = 0;
	int32 TooLarge = 0, Errors = 0;
	Game->OnFrameTooLarge.AddLambda([&](int64 B, int64 L) { ++TooLarge; FrameBytes = B; Limit = L; });
	Game->OnServerError.AddLambda([&](const FString&) { ++Errors; });
	H.Socket().ServerText(TEXT("{\"type\":\"error\",\"code\":\"frame_too_large\",\"error\":\"A frame was not sent.\",\"bytes\":2000000,\"limit\":1048576}"));
	CHECK_EQ(FrameBytes, static_cast<int64>(2000000));
	CHECK_EQ(Limit, static_cast<int64>(1048576));
	H.Socket().ServerText(TEXT("{\"type\":\"error\",\"error\":\"Not your turn.\"}"));
	CHECK_EQ(TooLarge, 1);
	CHECK_EQ(Errors, 2);
}

TEST(GameSocket, LaunchCredentialBuysTicketWithLaunchToken)
{
	FProtocolHarness H;
	FStarhermitScopedToken Launch;
	Launch.Token = TEXT("launch-xyz");
	H.Credentials->SetLaunchToken(TEXT("chess"), Launch);
	auto Game = MakeShared<FStarhermitGameConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid, true, TEXT("chess"));
	Game->Connect();
	CHECK_EQ(H.Transport->Header(0, TEXT("Authorization")), TEXT("Bearer launch-xyz"));
	CHECK_EQ(H.Sockets->Sockets.Num(), 1);
}

TEST(GameSocket, CommandFramesAreExact)
{
	FProtocolHarness H;
	auto Game = MakeShared<FStarhermitGameConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid);
	Game->Connect();
	H.Socket().AcceptConnection();

	CHECK(Game->SendCommand(Json(TEXT("{\"move\":\"e4\",\"n\":1}"))));
	CHECK(Game->SendRealtimeInput(Json(TEXT("{\"type\":\"spoof\",\"x\":0.5,\"realtime\":false,\"keys\":[1,2]}"))));
	FStarhermitError Error;
	CHECK(!Game->SendRealtimeInput(Json(TEXT("[1]")), &Error));
	CHECK(Error.Kind == EStarhermitErrorKind::Protocol);
	CHECK(!Game->SendCommand(FStarhermitJsonValue(), &Error));

	REQUIRE(H.Socket().SentText.Num() == 2);
	CHECK_EQ(H.Socket().SentText[0], TEXT("{\"type\":\"cmd\",\"data\":{\"move\":\"e4\",\"n\":1}}"));
	CHECK_EQ(H.Socket().SentText[1], TEXT("{\"type\":\"cmd\",\"data\":{\"type\":\"input\",\"realtime\":true,\"x\":0.5,\"keys\":[1,2]}}"));
}

TEST(GameSocket, DecodesEveryServerFrame)
{
	FProtocolHarness H;
	auto Game = MakeShared<FStarhermitGameConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid);
	Game->Connect();
	H.Socket().AcceptConnection();

	FStarhermitJsonValue GameData;
	FStarhermitGameAchievementUnlock Unlock;
	FString PresenceUser;
	bool bOnline = false;
	FString ServerError;
	FStarhermitGameMembershipChange Membership;
	FString ResumedSession;
	int64 Lost = -1;
	FStarhermitGameSessionNotice Paused;
	Game->OnGameFrame.AddLambda([&](const FStarhermitJsonValue& D) { GameData = D; });
	Game->OnAchievementUnlocked.AddLambda([&](const FStarhermitGameAchievementUnlock& A) { Unlock = A; });
	Game->OnPresenceChanged.AddLambda([&](const FString& U, bool bOn) { PresenceUser = U; bOnline = bOn; });
	Game->OnServerError.AddLambda([&](const FString& E) { ServerError = E; });
	Game->OnMembershipChanged.AddLambda([&](const FStarhermitGameMembershipChange& M) { Membership = M; });
	Game->OnSessionResumed.AddLambda([&](const FString& S, int64 Ms) { ResumedSession = S; Lost = Ms; });
	Game->OnSessionPaused.AddLambda([&](const FStarhermitGameSessionNotice& N) { Paused = N; });

	H.Socket().ServerText(TEXT("{\"type\":\"game\",\"data\":{\"type\":\"snap\",\"tick\":12345678901234}}"));
	CHECK_EQ(GameData[TEXT("type")].AsString(), TEXT("snap"));
	CHECK_EQ(GameData[TEXT("tick")].AsInt64(), static_cast<int64>(12345678901234LL));

	H.Socket().ServerText(TEXT("{\"type\":\"achievement\",\"data\":{\"key\":\"first_win\",\"name\":\"First win\",\"description\":\"Win once\",\"icon\":null,\"points\":10,"
		"\"unlockedAt\":\"2026-10-26T12:00:00+00:00\"}}"));
	CHECK_EQ(Unlock.Key, TEXT("first_win"));
	CHECK_EQ(Unlock.Points, 10);
	CHECK(Unlock.Icon.IsEmpty());
	CHECK(Unlock.UnlockedAt == FDateTime(2026, 10, 26, 12, 0, 0));

	H.Socket().ServerText(TEXT("{\"type\":\"presence\",\"userId\":\"u2\",\"online\":true}"));
	CHECK_EQ(PresenceUser, TEXT("u2"));
	CHECK(bOnline);

	H.Socket().ServerText(TEXT("{\"type\":\"error\",\"error\":\"Not your turn.\"}"));
	CHECK_EQ(ServerError, TEXT("Not your turn."));

	H.Socket().ServerText(FString(TEXT("{\"type\":\"membership\",\"sessionId\":\"")) + SessionGuid + TEXT("\",\"change\":\"joined\",\"userId\":\"u3\",\"name\":\"cy\",\"team\":1,\"slot\":null}"));
	CHECK_EQ(Membership.Change, TEXT("joined"));
	CHECK_EQ(Membership.Name, TEXT("cy"));
	CHECK(Membership.Team.IsSet() && Membership.Team.GetValue() == 1);
	CHECK(!Membership.Slot.IsSet());

	H.Socket().ServerText(FString(TEXT("{\"type\":\"resumed\",\"sessionId\":\"")) + SessionGuid + TEXT("\",\"lostMs\":1500}"));
	CHECK_EQ(ResumedSession, FString(SessionGuid));
	CHECK_EQ(Lost, static_cast<int64>(1500));

	H.Socket().ServerText(FString(TEXT("{\"type\":\"paused\",\"sessionId\":\"")) + SessionGuid + TEXT("\",\"reason\":\"server_lost\"}"));
	CHECK_EQ(Paused.Reason, TEXT("server_lost"));
	// A paused world resumes on the next connection: the drop that follows reconnects.
	H.Socket().ServerClose(1006, TEXT(""), false);
	CHECK(Game->GetState() == EStarhermitConnectionState::Reconnecting);
}

TEST(GameSocket, AbandonedStopsReconnecting)
{
	FProtocolHarness H;
	auto Game = MakeShared<FStarhermitGameConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid);
	Game->Connect();
	H.Socket().AcceptConnection();
	FStarhermitGameSessionNotice Notice;
	Game->OnSessionAbandoned.AddLambda([&](const FStarhermitGameSessionNotice& N) { Notice = N; });
	H.Socket().ServerText(FString(TEXT("{\"type\":\"abandoned\",\"sessionId\":\"")) + SessionGuid + TEXT("\",\"reason\":\"players_left\"}"));
	CHECK_EQ(Notice.Reason, TEXT("players_left"));
	CHECK_EQ(Notice.SessionId, FString(SessionGuid));
	H.Socket().ServerClose(1006, TEXT(""), false);
	H.Scheduler->RunAll();
	CHECK(Game->GetState() == EStarhermitConnectionState::Disconnected);
	CHECK_EQ(H.Sockets->Sockets.Num(), 1);
}

TEST(GameSocket, UnknownFrameAndReconnectEvent)
{
	FProtocolHarness H;
	auto Game = MakeShared<FStarhermitGameConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid);
	FString Type;
	FStarhermitJsonValue Frame;
	int32 Reconnects = 0;
	Game->OnUnknownFrame.AddLambda([&](const FString& T, const FStarhermitJsonValue& F) { Type = T; Frame = F; });
	Game->OnReconnected.AddLambda([&]() { ++Reconnects; });
	Game->Connect();
	H.Socket().AcceptConnection();
	H.Socket().ServerText(TEXT("{\"t\":\"x\",\"type\":\"keyframe\",\"e\":3}"));
	CHECK_EQ(Type, TEXT("keyframe"));
	CHECK_EQ(Frame[TEXT("e")].AsInt32(), 3);
	H.Socket().ServerClose(1001, TEXT("Resume failed; try again"));
	H.Scheduler->Advance(1.0);
	H.Socket().AcceptConnection();
	CHECK_EQ(Reconnects, 1);
}

TEST(GameSocket, SupersededCloseStopsReconnecting)
{
	FProtocolHarness H;
	auto Game = MakeShared<FStarhermitGameConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid);
	Game->Connect();
	H.Socket().AcceptConnection();
	H.Socket().ServerClose(1008, TEXT("Superseded by a newer connection"));
	CHECK(Game->GetState() == EStarhermitConnectionState::Faulted);
}

// ---------------------------------------------------------------------------------------------
// Realtime rooms
// ---------------------------------------------------------------------------------------------

TEST(RealtimeSocket, UrlCarriesRoom)
{
	FProtocolHarness H;
	auto Room = MakeShared<FStarhermitRealtimeConnection>(H.Rest.ToSharedRef(), H.Sockets, RoomGuid);
	Room->Connect();
	CHECK_EQ(H.Socket().Url, FString(TEXT("wss://api.test/ws/v1/realtime?roomId=")) + RoomGuid + TEXT("&ticket=tkt"));
}

TEST(RealtimeSocket, BinaryStripsDotNetSenderPrefix)
{
	FProtocolHarness H;
	auto Room = MakeShared<FStarhermitRealtimeConnection>(H.Rest.ToSharedRef(), H.Sockets, RoomGuid);
	Room->Connect();
	H.Socket().AcceptConnection();
	FString Sender;
	TArray<uint8> Payload;
	Room->OnBinaryReceived.AddLambda([&](const FString& S, const TArray<uint8>& P) { Sender = S; Payload = P; });
	int32 Errors = 0;
	Room->OnError.AddLambda([&](const FStarhermitError&) { ++Errors; });

	// .NET Guid.ToByteArray of 00112233-4455-6677-8899-aabbccddeeff: first three groups little-endian.
	H.Socket().ServerBinary(Bytes({0x33, 0x22, 0x11, 0x00, 0x55, 0x44, 0x77, 0x66, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 7, 0, 9}));
	CHECK_EQ(Sender, FString(PeerGuid));
	REQUIRE(Payload.Num() == 3);
	CHECK_EQ(Payload[0], 7);
	CHECK_EQ(Payload[1], 0);
	CHECK_EQ(Payload[2], 9);

	H.Socket().ServerBinary(Bytes({1, 2, 3}));
	CHECK_EQ(Errors, 1);
}

TEST(RealtimeSocket, OutboundFramesAreExact)
{
	FProtocolHarness H;
	auto Room = MakeShared<FStarhermitRealtimeConnection>(H.Rest.ToSharedRef(), H.Sockets, RoomGuid);
	Room->Connect();
	H.Socket().AcceptConnection();

	CHECK(Room->SendPayload(Bytes({1, 2, 3})));
	CHECK(Room->SendChat(Json(TEXT("{\"text\":\"gg\",\"from\":\"forged\",\"type\":\"event\"}"))));
	CHECK(Room->SendReady(true));
	CHECK(Room->SendEvent(Json(TEXT("{\"name\":\"round\",\"n\":2}"))));
	CHECK(Room->SendEvent(FStarhermitJsonValue()));
	FStarhermitError Error;
	CHECK(!Room->SendChat(Json(TEXT("\"text\"")), &Error));

	REQUIRE(H.Socket().SentBinary.Num() == 1);
	CHECK(H.Socket().SentBinary[0] == Bytes({1, 2, 3}));
	REQUIRE(H.Socket().SentText.Num() == 4);
	CHECK_EQ(H.Socket().SentText[0], TEXT("{\"type\":\"chat\",\"text\":\"gg\"}"));
	CHECK_EQ(H.Socket().SentText[1], TEXT("{\"type\":\"ready\",\"ready\":true}"));
	CHECK_EQ(H.Socket().SentText[2], TEXT("{\"type\":\"event\",\"name\":\"round\",\"n\":2}"));
	CHECK_EQ(H.Socket().SentText[3], TEXT("{\"type\":\"event\"}"));
}

TEST(RealtimeSocket, AddressedFramesAreExact)
{
	FProtocolHarness H;
	auto Room = MakeShared<FStarhermitRealtimeConnection>(H.Rest.ToSharedRef(), H.Sockets, RoomGuid, false, FString(), true);
	Room->Connect();
	CHECK_EQ(H.Socket().Url, FString(TEXT("wss://api.test/ws/v1/realtime?roomId=")) + RoomGuid + TEXT("&proto=2&ticket=tkt"));
	H.Socket().AcceptConnection();

	TArray<FString> Peer;
	Peer.Add(PeerGuid);
	CHECK(Room->SendHostPayload(Bytes({7, 9})));
	CHECK(Room->SendHostPayload(Bytes({7, 9}), Peer));
	REQUIRE(H.Socket().SentBinary.Num() == 2);
	CHECK(H.Socket().SentBinary[0] == Bytes({0, 7, 9}));
	CHECK(H.Socket().SentBinary[1] == Bytes({1, 0x33, 0x22, 0x11, 0x00, 0x55, 0x44, 0x77, 0x66, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 7, 9}));

	CHECK(Room->SendEventTo(Peer, Json(TEXT("{\"name\":\"deal\",\"to\":\"forged\"}"))));
	CHECK(Room->SendChatTo(TArray<FString>(), Json(TEXT("{\"text\":\"psst\"}"))));
	REQUIRE(H.Socket().SentText.Num() == 2);
	CHECK_EQ(H.Socket().SentText[0], FString(TEXT("{\"type\":\"event\",\"to\":[\"")) + PeerGuid + TEXT("\"],\"name\":\"deal\"}"));
	CHECK_EQ(H.Socket().SentText[1], TEXT("{\"type\":\"chat\",\"to\":[],\"text\":\"psst\"}"));
}

TEST(RealtimeSocket, BadAddressesAreRefusedLocally)
{
	FProtocolHarness H;
	auto Room = MakeShared<FStarhermitRealtimeConnection>(H.Rest.ToSharedRef(), H.Sockets, RoomGuid, false, FString(), true);
	Room->Connect();
	H.Socket().AcceptConnection();
	FStarhermitError Error;
	TArray<FString> NotAGuid;
	NotAGuid.Add(TEXT("p1"));
	CHECK(!Room->SendHostPayload(Bytes({1}), NotAGuid, &Error));
	CHECK(Error.Kind == EStarhermitErrorKind::Protocol);
	TArray<FString> TooMany;
	for (int32 I = 0; I <= FStarhermitRealtimeConnection::MaxRecipients; ++I) TooMany.Add(PeerGuid);
	CHECK(!Room->SendEventTo(TooMany, FStarhermitJsonValue(), &Error));

	FProtocolHarness H1;
	auto Plain = MakeShared<FStarhermitRealtimeConnection>(H1.Rest.ToSharedRef(), H1.Sockets, RoomGuid);
	Plain->Connect();
	H1.Socket().AcceptConnection();
	CHECK(!Plain->SendHostPayload(Bytes({1}), TArray<FString>(), &Error));
	CHECK_EQ(H.Socket().SentBinary.Num() + H.Socket().SentText.Num() + H1.Socket().SentBinary.Num(), 0);
}

TEST(RealtimeSocket, AlliesAndHostedCrew)
{
	FProtocolHarness H;
	auto Room = MakeShared<FStarhermitRealtimeConnection>(H.Rest.ToSharedRef(), H.Sockets, RoomGuid);
	Room->Connect();
	H.Socket().AcceptConnection();
	FStarhermitRealtimeAlly Joined, Left;
	FString SeatCrew, SeatParticipant, LeaveReason;
	FStarhermitRealtimeAgentAction Action;
	Room->OnAllyJoined.AddLambda([&](const FStarhermitRealtimeAlly& A) { Joined = A; });
	Room->OnAllyLeft.AddLambda([&](const FStarhermitRealtimeAlly& A) { Left = A; });
	Room->OnAgentSeated.AddLambda([&](const FString& C, const FString& P) { SeatCrew = C; SeatParticipant = P; });
	Room->OnAgentAction.AddLambda([&](const FStarhermitRealtimeAgentAction& A) { Action = A; });
	Room->OnAgentLeft.AddLambda([&](const FString&, const FString& R) { LeaveReason = R; });

	H.Socket().ServerText(TEXT("{\"type\":\"ally-joined\",\"participantId\":\"p3\",\"userId\":\"u3\",\"alliedWithUserId\":\"u1\",\"guildId\":\"g1\"}"));
	CHECK_EQ(Joined.ParticipantId, TEXT("p3"));
	CHECK_EQ(Joined.AlliedWithUserId, TEXT("u1"));
	H.Socket().ServerText(TEXT("{\"type\":\"ally-left\",\"participantId\":\"p3\",\"userId\":\"u3\",\"alliedWithUserId\":\"u1\",\"guildId\":null}"));
	CHECK_EQ(Left.UserId, TEXT("u3"));
	CHECK(Left.GuildId.IsEmpty());
	H.Socket().ServerText(TEXT("{\"type\":\"agent-seat\",\"crewId\":\"c1\",\"participantId\":\"p4\"}"));
	CHECK_EQ(SeatCrew, TEXT("c1"));
	CHECK_EQ(SeatParticipant, TEXT("p4"));
	H.Socket().ServerText(TEXT("{\"type\":\"agent-act\",\"crewId\":\"c1\",\"call\":\"k1\",\"tool\":\"move\",\"args\":{\"x\":2}}"));
	CHECK_EQ(Action.Tool, TEXT("move"));
	CHECK_EQ(Action.Args[TEXT("x")].AsInt32(), 2);
	H.Socket().ServerText(TEXT("{\"type\":\"agent-leave\",\"crewId\":\"c1\",\"reason\":\"balance\"}"));
	CHECK_EQ(LeaveReason, TEXT("balance"));

	CHECK(Room->SendAgentAvailable(true, 2));
	CHECK(Room->SendAgentTools(TEXT("c1"), Json(TEXT("[{\"name\":\"move\"}]"))));
	CHECK(!Room->SendAgentTools(TEXT("c1"), Json(TEXT("{}"))));
	CHECK(Room->SendAgentObservation(TEXT("c1"), 5, Json(TEXT("{\"hp\":3}")), TEXT("Low health.")));
	CHECK(Room->SendAgentResult(TEXT("c1"), TEXT("k1"), false, TEXT("Blocked.")));
	REQUIRE(H.Socket().SentText.Num() == 4);
	CHECK_EQ(H.Socket().SentText[0], FString(TEXT("{\"type\":\"agent-available\",\"available\":true,\"roomId\":\"")) + RoomGuid + TEXT("\",\"max\":2}"));
	CHECK_EQ(H.Socket().SentText[1], TEXT("{\"type\":\"agent-tools\",\"crewId\":\"c1\",\"tools\":[{\"name\":\"move\"}]}"));
	CHECK_EQ(H.Socket().SentText[2], TEXT("{\"type\":\"agent-observation\",\"crewId\":\"c1\",\"seq\":5,\"state\":{\"hp\":3},\"summary\":\"Low health.\"}"));
	CHECK_EQ(H.Socket().SentText[3], TEXT("{\"type\":\"agent-result\",\"crewId\":\"c1\",\"call\":\"k1\",\"ok\":false,\"message\":\"Blocked.\"}"));
}

TEST(RealtimeSocket, DecodesRosterPresenceAndControlFrames)
{
	FProtocolHarness H;
	auto Room = MakeShared<FStarhermitRealtimeConnection>(H.Rest.ToSharedRef(), H.Sockets, RoomGuid);
	Room->Connect();
	H.Socket().AcceptConnection();

	FStarhermitRealtimeRoster Roster;
	FString PresenceUser;
	bool bOnline = true;
	TArray<FStarhermitRealtimeControlFrame> Controls;
	FString ReadyFrom;
	bool bReady = false;
	Room->OnRoster.AddLambda([&](const FStarhermitRealtimeRoster& R) { Roster = R; });
	Room->OnPresenceChanged.AddLambda([&](const FString& U, bool bOn) { PresenceUser = U; bOnline = bOn; });
	Room->OnEvent.AddLambda([&](const FStarhermitRealtimeControlFrame& C) { Controls.Add(C); });
	Room->OnChat.AddLambda([&](const FStarhermitRealtimeControlFrame& C) { Controls.Add(C); });
	Room->OnReadyFrame.AddLambda([&](const FStarhermitRealtimeControlFrame& C) { Controls.Add(C); });
	Room->OnReadyChanged.AddLambda([&](const FString& F, bool bR) { ReadyFrom = F; bReady = bR; });

	H.Socket().ServerText(FString(TEXT("{\"type\":\"roster\",\"roomId\":\"")) + RoomGuid + TEXT("\",\"status\":\"Playing\",\"gameSessionId\":null,\"participants\":["
		"{\"id\":\"p1\",\"userId\":\"u1\",\"username\":\"al\",\"isAi\":false,\"isHost\":true,\"team\":0,\"slot\":0,\"joinedAt\":\"2026-10-26T12:00:00Z\",\"leftAt\":null},"
		"{\"id\":\"p2\",\"userId\":null,\"username\":\"Bot\",\"isAi\":true,\"isHost\":false,\"team\":1,\"slot\":0,\"joinedAt\":\"2026-10-26T12:00:00Z\",\"leftAt\":null}]}"));
	CHECK_EQ(Roster.RoomId, FString(RoomGuid));
	CHECK_EQ(Roster.Status, TEXT("Playing"));
	CHECK(Roster.GameSessionId.IsEmpty());
	REQUIRE(Roster.Participants.Num() == 2);
	CHECK(Roster.Participants[0].bIsHost);
	CHECK(Roster.Participants[1].bIsAi);
	CHECK_EQ(Roster.Participants[1].Team, 1);

	H.Socket().ServerText(TEXT("{\"type\":\"presence\",\"userId\":\"u2\",\"online\":false}"));
	CHECK_EQ(PresenceUser, TEXT("u2"));
	CHECK(!bOnline);

	H.Socket().ServerText(TEXT("{\"type\":\"event\",\"name\":\"round\",\"from\":\"p1\"}"));
	H.Socket().ServerText(TEXT("{\"type\":\"chat\",\"text\":\"gl\",\"from\":\"p2\"}"));
	H.Socket().ServerText(TEXT("{\"type\":\"ready\",\"ready\":true,\"from\":\"p2\"}"));
	REQUIRE(Controls.Num() == 3);
	CHECK_EQ(Controls[0].Type, TEXT("event"));
	CHECK_EQ(Controls[0].From, TEXT("p1"));
	CHECK_EQ(Controls[0].Frame[TEXT("name")].AsString(), TEXT("round"));
	CHECK_EQ(Controls[1].Type, TEXT("chat"));
	CHECK_EQ(Controls[1].Frame[TEXT("text")].AsString(), TEXT("gl"));
	CHECK_EQ(Controls[2].Type, TEXT("ready"));
	CHECK_EQ(ReadyFrom, TEXT("p2"));
	CHECK(bReady);
}

TEST(RealtimeSocket, ResultEndsTheRoomWithoutReconnecting)
{
	FProtocolHarness H;
	auto Room = MakeShared<FStarhermitRealtimeConnection>(H.Rest.ToSharedRef(), H.Sockets, RoomGuid);
	Room->Connect();
	H.Socket().AcceptConnection();
	FStarhermitRealtimeResult Result;
	Room->OnResult.AddLambda([&](const FStarhermitRealtimeResult& R) { Result = R; });
	H.Socket().ServerText(FString(TEXT("{\"type\":\"result\",\"roomId\":\"")) + RoomGuid + TEXT("\",\"teamScores\":[3,1],\"metadata\":{\"mvp\":\"al\"}}"));
	REQUIRE(Result.TeamScores.Num() == 2);
	CHECK_EQ(Result.TeamScores[0], 3);
	CHECK_EQ(Result.Metadata[TEXT("mvp")].AsString(), TEXT("al"));
	H.Socket().ServerClose(1000, TEXT("result"));
	H.Scheduler->RunAll();
	CHECK(Room->GetState() == EStarhermitConnectionState::Disconnected);
	CHECK_EQ(H.Sockets->Sockets.Num(), 1);
}

TEST(RealtimeSocket, ClosedRosterStopsReconnectingAndUnknownIsKept)
{
	FProtocolHarness H;
	auto Room = MakeShared<FStarhermitRealtimeConnection>(H.Rest.ToSharedRef(), H.Sockets, RoomGuid);
	Room->Connect();
	H.Socket().AcceptConnection();
	FString Type;
	Room->OnUnknownFrame.AddLambda([&](const FString& T, const FStarhermitJsonValue&) { Type = T; });
	H.Socket().ServerText(TEXT("{\"type\":\"migrate\",\"to\":\"p2\"}"));
	CHECK_EQ(Type, TEXT("migrate"));
	H.Socket().ServerText(TEXT("{\"type\":\"roster\",\"roomId\":\"r\",\"status\":\"Closed\",\"participants\":[]}"));
	H.Socket().ServerClose(1006, TEXT(""), false);
	CHECK(Room->GetState() == EStarhermitConnectionState::Disconnected);
}

TEST(RealtimeSocket, ReconnectRaisesEvent)
{
	FProtocolHarness H;
	auto Room = MakeShared<FStarhermitRealtimeConnection>(H.Rest.ToSharedRef(), H.Sockets, RoomGuid);
	int32 Reconnects = 0;
	Room->OnReconnected.AddLambda([&]() { ++Reconnects; });
	Room->Connect();
	H.Socket().AcceptConnection();
	H.Socket().ServerClose(1006, TEXT(""), false);
	H.Scheduler->Advance(1.0);
	H.Socket().AcceptConnection();
	CHECK_EQ(Reconnects, 1);
}

// ---------------------------------------------------------------------------------------------
// Relay
// ---------------------------------------------------------------------------------------------

TEST(RelaySocket, UrlAndOpaqueBinaryBothWays)
{
	FProtocolHarness H;
	auto Relay = MakeShared<FStarhermitRelayConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid, TEXT("title-1"));
	Relay->Connect();
	CHECK_EQ(H.Socket().Url, FString(TEXT("wss://api.test/ws/v1/relay?sessionId=")) + SessionGuid + TEXT("&titleId=title-1&ticket=tkt"));
	H.Socket().AcceptConnection();

	TArray<uint8> Received;
	Relay->OnPayloadReceived.AddLambda([&](const TArray<uint8>& P) { Received = P; });
	H.Socket().ServerBinary(Bytes({0x33, 0x22, 0x11, 0x00, 9}));
	CHECK(Received == Bytes({0x33, 0x22, 0x11, 0x00, 9}));

	CHECK(Relay->SendPayload(Bytes({4, 5})));
	REQUIRE(H.Socket().SentBinary.Num() == 1);
	CHECK(H.Socket().SentBinary[0] == Bytes({4, 5}));
	CHECK_EQ(H.Socket().SentText.Num(), 0);

	FString Type;
	FStarhermitJsonValue Frame;
	Relay->OnUnknownFrame.AddLambda([&](const FString& T, const FStarhermitJsonValue& F) { Type = T; Frame = F; });
	H.Socket().ServerText(TEXT("{\"type\":\"kick\",\"why\":\"afk\"}"));
	CHECK_EQ(Type, TEXT("kick"));
	CHECK_EQ(Frame[TEXT("why")].AsString(), TEXT("afk"));
	H.Socket().ServerText(TEXT("hello"));
	CHECK(Type.IsEmpty());
	CHECK_EQ(Frame.AsString(), TEXT("hello"));
}

TEST(RelaySocket, JoinAndConnectJoinsTheRosterFirst)
{
	FProtocolHarness H;
	H.Transport->Route(TEXT("/join"), FFakeReply::Json(200, TEXT("{\"id\":\"s\"}")));
	auto Relay = MakeShared<FStarhermitRelayConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid, TEXT("title-1"));
	bool bConnected = false;
	Relay->JoinAndConnect([&](const TStarhermitResult<FStarhermitNoContent>& R) { bConnected = R.IsOk(); });
	const int32 Join = H.RequestIndex(FString(TEXT("relay/")) + SessionGuid + TEXT("/join"));
	CHECK_EQ(Join, 0);
	CHECK_EQ(H.Transport->Sent[0].Method, TEXT("POST"));
	REQUIRE(H.Sockets->Sockets.Num() == 1);
	H.Socket().AcceptConnection();
	CHECK(bConnected);
}

TEST(RelaySocket, JoinRefusalFailsTheConnect)
{
	FProtocolHarness H;
	H.Transport->Route(TEXT("/join"), FFakeReply::Json(403, TEXT("{\"error\":\"not a participant\"}")));
	auto Relay = MakeShared<FStarhermitRelayConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid, TEXT("title-1"));
	FStarhermitError Error;
	Relay->JoinAndConnect([&](const TStarhermitResult<FStarhermitNoContent>& R) { if (R.IsError()) Error = R.GetError(); });
	CHECK_EQ(Error.Status, 403);
	CHECK_EQ(H.Sockets->Sockets.Num(), 0);
}

TEST(RelaySocket, ReconnectRejoinsBeforeTheHandshake)
{
	FProtocolHarness H;
	H.Transport->Route(TEXT("/join"), FFakeReply::Json(200, TEXT("{\"id\":\"s\"}")));
	auto Relay = MakeShared<FStarhermitRelayConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid, TEXT("title-1"));
	int32 Rejoined = 0;
	Relay->OnRejoined.AddLambda([&]() { ++Rejoined; });
	Relay->Connect();
	H.Socket().AcceptConnection();
	const int32 Before = H.Transport->Sent.Num();
	H.Socket().ServerClose(1006, TEXT(""), false);
	REQUIRE(H.Transport->Sent.Num() == Before + 1);
	CHECK(H.Transport->Sent[Before].Url.Contains(TEXT("/join"), ESearchCase::CaseSensitive));
	CHECK_EQ(H.Sockets->Sockets.Num(), 1); // still backing off: the join comes first
	H.Scheduler->Advance(1.0);
	REQUIRE(H.Sockets->Sockets.Num() == 2);
	CHECK(H.Transport->Sent.Last().Url.Contains(TEXT("connection-tickets"), ESearchCase::CaseSensitive));
	H.Socket().AcceptConnection();
	CHECK_EQ(Rejoined, 1);
}

TEST(RelaySocket, RejoinRefusedStopsReconnecting)
{
	FProtocolHarness H;
	auto Relay = MakeShared<FStarhermitRelayConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid, TEXT("title-1"));
	Relay->Connect();
	H.Socket().AcceptConnection();
	H.Transport->Route(TEXT("/join"), FFakeReply::Json(403, TEXT("{\"error\":\"left the match\"}")));
	FStarhermitError Failed;
	Relay->OnRejoinFailed.AddLambda([&](const FStarhermitError& E) { Failed = E; });
	H.Socket().ServerClose(1006, TEXT(""), false);
	H.Scheduler->RunAll();
	CHECK_EQ(Failed.Status, 403);
	CHECK_EQ(H.Sockets->Sockets.Num(), 1);
	CHECK(Relay->GetState() == EStarhermitConnectionState::Disconnected);
}

TEST(RelaySocket, AlreadyJoinedConflictStillReconnects)
{
	FProtocolHarness H;
	auto Relay = MakeShared<FStarhermitRelayConnection>(H.Rest.ToSharedRef(), H.Sockets, SessionGuid, TEXT("title-1"));
	Relay->Connect();
	H.Socket().AcceptConnection();
	H.Transport->Route(TEXT("/join"), FFakeReply::Json(409, TEXT("{\"error\":\"User already joined this session.\"}")));
	H.Socket().ServerClose(1006, TEXT(""), false);
	H.Scheduler->Advance(1.0);
	CHECK_EQ(H.Sockets->Sockets.Num(), 2);
}

// ---------------------------------------------------------------------------------------------
// Game upload
// ---------------------------------------------------------------------------------------------

namespace
{
	TSharedRef<FStarhermitGameUploadConnection> MakeUpload(FProtocolHarness& H, const FString& GameId = TEXT("g1"))
	{
		FStarhermitGameUploadTarget Target;
		Target.GameId = GameId;
		auto Upload = MakeShared<FStarhermitGameUploadConnection>(H.Rest.ToSharedRef(), H.Sockets, Target);
		Upload->ChunkBytes = 4;
		return Upload;
	}

	TArray<uint8> Archive(int32 Count)
	{
		TArray<uint8> Data;
		for (int32 I = 0; I < Count; ++I) Data.Add(static_cast<uint8>(I));
		return Data;
	}

	const TCHAR* ReadyFrame = TEXT("{\"type\":\"ready\",\"mode\":\"bundle\",\"apply\":\"replace\",\"limitBytes\":100,\"heartbeatSeconds\":15}");
}

TEST(GameUploadSocket, UrlForPushAndCreate)
{
	FProtocolHarness H;
	FStarhermitGameUploadTarget Push;
	Push.GameId = TEXT("g1");
	Push.Apply = EStarhermitGameUploadApply::Merge;
	auto Upload = MakeShared<FStarhermitGameUploadConnection>(H.Rest.ToSharedRef(), H.Sockets, Push);
	Upload->Connect();
	CHECK_EQ(H.Socket().Url, TEXT("wss://api.test/ws/v1/game-upload?gameId=g1&mode=merge&ticket=tkt"));

	FProtocolHarness H2;
	FStarhermitGameUploadTarget Create;
	Create.DisplayName = TEXT("Void Marshals");
	Create.LaunchPath = TEXT("index.html");
	auto Created = MakeShared<FStarhermitGameUploadConnection>(H2.Rest.ToSharedRef(), H2.Sockets, Create);
	Created->Connect();
	CHECK_EQ(H2.Socket().Url, TEXT("wss://api.test/ws/v1/game-upload?displayName=Void%20Marshals&launchPath=index.html&ticket=tkt"));
}

TEST(GameUploadSocket, ReadyThenChunksThenCompleteThenResult)
{
	FProtocolHarness H;
	auto Upload = MakeUpload(H);
	FStarhermitGameUploadReady Ready;
	TArray<int64> Acks;
	FStarhermitGameUploadProgress Progress;
	FStarhermitGameUploadResult Result;
	int32 Failures = 0;
	Upload->OnReady.AddLambda([&](const FStarhermitGameUploadReady& R) { Ready = R; });
	Upload->OnAcknowledged.AddLambda([&](int64 B) { Acks.Add(B); });
	Upload->OnProgress.AddLambda([&](const FStarhermitGameUploadProgress& P) { Progress = P; });
	Upload->OnCompleted.AddLambda([&](const FStarhermitGameUploadResult& R) { Result = R; });
	Upload->OnFailed.AddLambda([&](const FStarhermitError&) { ++Failures; });

	REQUIRE(Upload->Upload(Archive(10)));
	FFakeSocket& Socket = H.Socket();
	Socket.AcceptConnection();
	CHECK_EQ(Socket.SentBinary.Num(), 0); // nothing before ready
	CHECK(Upload->GetPhase() == EStarhermitGameUploadPhase::WaitingForReady);

	Socket.ServerText(ReadyFrame);
	CHECK_EQ(Ready.Mode, TEXT("bundle"));
	CHECK_EQ(Ready.Apply, TEXT("replace"));
	CHECK_EQ(Ready.LimitBytes, static_cast<int64>(100));
	CHECK_EQ(Ready.HeartbeatSeconds, 15);

	REQUIRE(Socket.SentBinary.Num() == 3);
	CHECK(Socket.SentBinary[0] == Bytes({0, 1, 2, 3}));
	CHECK(Socket.SentBinary[1] == Bytes({4, 5, 6, 7}));
	CHECK(Socket.SentBinary[2] == Bytes({8, 9}));
	REQUIRE(Socket.SentText.Num() == 1);
	CHECK_EQ(Socket.SentText[0], TEXT("{\"type\":\"complete\"}"));
	CHECK(Upload->GetPhase() == EStarhermitGameUploadPhase::Publishing);

	Socket.ServerText(TEXT("{\"type\":\"ack\",\"bytesReceived\":10}"));
	Socket.ServerText(TEXT("{\"type\":\"progress\",\"phase\":\"publishing\",\"bytesReceived\":10}"));
	CHECK_EQ(Acks.Num(), 1);
	CHECK_EQ(Progress.Phase, TEXT("publishing"));
	CHECK_EQ(Progress.BytesReceived, static_cast<int64>(10));

	Socket.ServerText(TEXT("{\"type\":\"result\",\"status\":200,\"clientPublished\":true,\"serverImageLoaded\":false,\"imageDigest\":null,\"bytesReceived\":10,"
		"\"mode\":\"replace\",\"filesRemoved\":0,\"engineVersion\":\"1.4.0\",\"deployWarning\":null}"));
	CHECK_EQ(Result.Status, 200);
	CHECK(!Result.bCreated);
	CHECK(Result.Bundle.bClientPublished);
	CHECK_EQ(Result.Bundle.BytesReceived, static_cast<int64>(10));
	CHECK_EQ(Result.Bundle.EngineVersion, TEXT("1.4.0"));
	CHECK(Upload->GetPhase() == EStarhermitGameUploadPhase::Succeeded);

	Socket.ServerClose(1000, TEXT("ok"));
	H.Scheduler->RunAll();
	CHECK_EQ(Failures, 0);
	CHECK(Upload->GetState() == EStarhermitConnectionState::Disconnected);
	CHECK_EQ(H.Sockets->Sockets.Num(), 1);
}

TEST(GameUploadSocket, ChunksArePacedByAcks)
{
	FProtocolHarness H;
	auto Upload = MakeUpload(H);
	Upload->MaxUnacknowledgedBytes = 8;
	Upload->Upload(Archive(20));
	H.Socket().AcceptConnection();
	H.Socket().ServerText(ReadyFrame);
	CHECK_EQ(H.Socket().SentBinary.Num(), 2);
	CHECK_EQ(Upload->GetBytesSent(), static_cast<int64>(8));
	H.Socket().ServerText(TEXT("{\"type\":\"ack\",\"bytesReceived\":8}"));
	CHECK_EQ(H.Socket().SentBinary.Num(), 4);
	H.Socket().ServerText(TEXT("{\"type\":\"ack\",\"bytesReceived\":16}"));
	CHECK_EQ(H.Socket().SentBinary.Num(), 5);
	REQUIRE(H.Socket().SentText.Num() == 1);
	CHECK_EQ(H.Socket().SentText[0], TEXT("{\"type\":\"complete\"}"));
}

TEST(GameUploadSocket, ArchiveOverAllowanceIsRefusedLocally)
{
	FProtocolHarness H;
	auto Upload = MakeUpload(H);
	FStarhermitError Failure;
	Upload->OnFailed.AddLambda([&](const FStarhermitError& E) { Failure = E; });
	Upload->Upload(Archive(101));
	FFakeSocket& Socket = H.Socket();
	Socket.AcceptConnection();
	Socket.ServerText(ReadyFrame);
	CHECK_EQ(Socket.SentBinary.Num(), 0);
	REQUIRE(Socket.SentText.Num() == 1);
	CHECK_EQ(Socket.SentText[0], TEXT("{\"type\":\"abort\"}"));
	CHECK(Socket.bClosed);
	CHECK_EQ(Failure.Status, 413);
	CHECK(Failure.Limit.IsSet() && Failure.Limit.GetValue() == 100);
	CHECK(Upload->GetPhase() == EStarhermitGameUploadPhase::Failed);
}

TEST(GameUploadSocket, AbortMidStreamSendsAbortAndPublishesNothing)
{
	FProtocolHarness H;
	auto Upload = MakeUpload(H);
	Upload->MaxUnacknowledgedBytes = 4;
	int32 Failures = 0;
	Upload->OnFailed.AddLambda([&](const FStarhermitError&) { ++Failures; });
	Upload->Upload(Archive(20));
	FFakeSocket& Socket = H.Socket();
	Socket.AcceptConnection();
	Socket.ServerText(ReadyFrame);
	CHECK_EQ(Socket.SentBinary.Num(), 1);
	CHECK(Upload->Abort());
	REQUIRE(Socket.SentText.Num() == 1);
	CHECK_EQ(Socket.SentText[0], TEXT("{\"type\":\"abort\"}"));
	CHECK(Socket.bClosed);
	CHECK(Upload->GetPhase() == EStarhermitGameUploadPhase::Aborted);
	CHECK_EQ(Failures, 0);
}

TEST(GameUploadSocket, AbortAfterCompleteIsRefused)
{
	FProtocolHarness H;
	auto Upload = MakeUpload(H);
	Upload->Upload(Archive(3));
	H.Socket().AcceptConnection();
	H.Socket().ServerText(ReadyFrame);
	CHECK(Upload->GetPhase() == EStarhermitGameUploadPhase::Publishing);
	FStarhermitError Error;
	CHECK(!Upload->Abort(&Error));
	CHECK(Error.Kind == EStarhermitErrorKind::Protocol);
	CHECK_EQ(H.Socket().SentText.Num(), 1);
}

TEST(GameUploadSocket, ManualStreamingWithoutAutoComplete)
{
	FProtocolHarness H;
	auto Upload = MakeUpload(H);
	Upload->Connect();
	H.Socket().AcceptConnection();
	FStarhermitError Error;
	CHECK(!Upload->SendChunk(Bytes({1}), &Error)); // before ready
	CHECK(!Upload->SendComplete(&Error));
	H.Socket().ServerText(ReadyFrame);
	CHECK(Upload->SendChunk(Bytes({1, 2})));
	CHECK(!Upload->SendChunk(Archive(99), &Error)); // 2 + 99 > 100
	CHECK_EQ(Error.Status, 413);
	CHECK(Upload->SendComplete());
	CHECK_EQ(H.Socket().SentBinary.Num(), 1);
	REQUIRE(H.Socket().SentText.Num() == 1);
	CHECK_EQ(H.Socket().SentText[0], TEXT("{\"type\":\"complete\"}"));

	FProtocolHarness H2;
	auto Held = MakeUpload(H2);
	Held->bAutoComplete = false;
	Held->Upload(Archive(5));
	H2.Socket().AcceptConnection();
	H2.Socket().ServerText(ReadyFrame);
	CHECK(Held->GetPhase() == EStarhermitGameUploadPhase::AwaitingComplete);
	CHECK_EQ(H2.Socket().SentText.Num(), 0);
	CHECK(Held->SendComplete());
	CHECK_EQ(H2.Socket().SentText[0], TEXT("{\"type\":\"complete\"}"));
}

TEST(GameUploadSocket, CreateResultAndServerError)
{
	FProtocolHarness H;
	auto Upload = MakeUpload(H, FString());
	FStarhermitGameUploadResult Result;
	Upload->OnCompleted.AddLambda([&](const FStarhermitGameUploadResult& R) { Result = R; });
	Upload->Upload(Archive(2));
	H.Socket().AcceptConnection();
	H.Socket().ServerText(TEXT("{\"type\":\"ready\",\"mode\":\"create\",\"apply\":\"replace\",\"limitBytes\":100,\"heartbeatSeconds\":15}"));
	H.Socket().ServerText(TEXT("{\"type\":\"result\",\"status\":201,\"game\":{\"id\":\"vm-1\",\"displayName\":\"Void Marshals\",\"launchPath\":\"index.html\"},\"bytesReceived\":2}"));
	CHECK(Result.bCreated);
	CHECK_EQ(Result.Status, 201);
	REQUIRE(Result.Created.Game.IsSet());
	CHECK_EQ(Result.Created.Game.GetValue().Id, TEXT("vm-1"));
	CHECK_EQ(Result.Created.Game.GetValue().DisplayName, TEXT("Void Marshals"));
	CHECK_EQ(Result.Created.BytesReceived, static_cast<int64>(2));

	FProtocolHarness H2;
	auto Refused = MakeUpload(H2);
	FStarhermitError Failure;
	Refused->OnFailed.AddLambda([&](const FStarhermitError& E) { Failure = E; });
	Refused->Upload(Archive(8));
	H2.Socket().AcceptConnection();
	H2.Socket().ServerText(TEXT("{\"type\":\"error\",\"status\":413,\"error\":\"The upload exceeds the 100 byte limit for one game.\",\"limitBytes\":100}"));
	CHECK(Failure.Kind == EStarhermitErrorKind::Api);
	CHECK_EQ(Failure.Status, 413);
	CHECK(Failure.IsQuotaExceeded());
	CHECK(Failure.Limit.IsSet() && Failure.Limit.GetValue() == 100);
	CHECK(Refused->GetPhase() == EStarhermitGameUploadPhase::Failed);
	H2.Socket().ServerClose(1009, TEXT("413"));
	CHECK_EQ(H2.Sockets->Sockets.Num(), 1);
}

TEST(GameUploadSocket, DropFailsTheUploadAndNeverReconnects)
{
	FProtocolHarness H;
	auto Upload = MakeUpload(H);
	Upload->MaxUnacknowledgedBytes = 4;
	FStarhermitError Failure;
	Upload->OnFailed.AddLambda([&](const FStarhermitError& E) { Failure = E; });
	FString Unknown;
	Upload->OnUnknownFrame.AddLambda([&](const FString& T, const FStarhermitJsonValue&) { Unknown = T; });
	Upload->Upload(Archive(20));
	H.Socket().AcceptConnection();
	H.Socket().ServerText(ReadyFrame);
	H.Socket().ServerText(TEXT("{\"type\":\"quota\",\"usedBytes\":4}"));
	CHECK_EQ(Unknown, TEXT("quota"));
	H.Socket().ServerClose(1006, TEXT(""), false);
	H.Scheduler->RunAll();
	CHECK(Failure.Kind == EStarhermitErrorKind::Transport);
	CHECK(Failure.Message.Contains(TEXT("nothing was published")));
	CHECK(Upload->GetPhase() == EStarhermitGameUploadPhase::Failed);
	CHECK_EQ(H.Sockets->Sockets.Num(), 1);
}
