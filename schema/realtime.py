"""Realtime rooms (RealtimeController, spec/rooms.html): generalized lobbies for fast-paced games -
create (optionally pre-seating AI), browse, join by code, invite, quick-join with filters,
matchmake as a party, seats, start, leave and host result submission.

Every route also accepts a game-scoped launch token, which may only touch rooms of its own game.
Errors are {"error": "..."} with the service's status (403 not host / wrong game scope, 404 room
not found, 409 wrong room state). Statuses are strings (Lobby, Open, Playing, Closed).

RealtimeRoom and RealtimeParticipant are also the shapes ws/v1/realtime carries: the "roster"
frame is {type, roomId, status, gameSessionId, participants: [RealtimeParticipant]}."""
from dsl import *


# ---------------------------------------------------------------------------------------------
# Models
# ---------------------------------------------------------------------------------------------

model("RealtimeRoomConfig", "A room's configuration as it was created and later reconfigured.", [
    field("teamCount", INT, "Number of teams."),
    field("seatsPerTeam", INT, "Seats on each team."),
    field("backfillAfterSeconds", INT, "Seconds after opening before empty seats are backfilled with AI and the match starts."),
    field("aiPlayers", INT, "AI players requested at creation. The roster, not this count, says who holds a seat."),
    field("backfillAiPlayers", INT, "Most empty seats the start-time backfill may give to AI; unset fills every empty seat, 0 starts with them empty.", opt=True),
    field("joinInProgress", BOOL, "Whether the room keeps taking players after its match starts."),
    field("alliesMayJoin", BOOL, "Whether seated players' guild mates may drop in beside them."),
    field("metadata", JSON, "Opaque per-game metadata the platform never interprets (JSON null when none)."),
])

model("RealtimeParticipant", "One seat holder in a room: a player or an AI. Also the participant shape of the realtime socket's roster frame.", [
    field("id", GUID, "Participant id (what seat assignments refer to)."),
    field("userId", GUID, "The player's account id; empty for an AI player.", opt=True),
    field("username", STR, "The name taken at join; show displayName instead."),
    field("displayName", STR, "The name to show."),
    field("isAi", BOOL, "Whether this seat is held by an AI player."),
    field("isHost", BOOL, "Whether this participant hosts the room."),
    field("team", INT, "Team index, 0-based."),
    field("slot", INT, "Seat index within the team, 0-based."),
    field("joinedAt", TIME, "When the seat was taken."),
    field("leftAt", TIME, "When the participant left; unset while seated.", opt=True),
    field("isCrew", BOOL, "Whether this seat is held by a player's AI Crew member."),
    field("crewOwnerId", GUID, "The player that crew member belongs to.", opt=True),
])

model("RealtimeRoom", "A realtime room as a participant sees it, with its roster and join code.", [
    field("id", GUID, "Room id."),
    field("gameSlug", STR, "The game the room belongs to."),
    field("hostUserId", GUID, "The host's account id."),
    field("status", STR, "Lobby, Open, Playing or Closed."),
    field("gameSessionId", GUID, "The game session bound to the room once it started, if the game has a server backend.", opt=True),
    field("config", "RealtimeRoomConfig", "The room's configuration."),
    field("participants", LIST("RealtimeParticipant"), "Everyone who has held a seat, in join order (those who left carry leftAt)."),
    field("createdAt", TIME, "When the room was created."),
    field("openedAt", TIME, "When the room was opened to quick-join.", opt=True),
    field("startedAt", TIME, "When the match started.", opt=True),
    field("closedAt", TIME, "When the room closed.", opt=True),
    field("result", JSON, "The match result once submitted: {teamScores, metadata} from the host, or the game script's own result document.", opt=True),
    field("name", STR, "The room's display name.", opt=True),
    field("joinCode", STR, "The code that takes a seat when shared; shown only to people in the room.", opt=True),
    field("isVisible", BOOL, "Whether the room is listed in the room browser."),
    field("revision", INT, "Configuration revision; pass it as expectedRevision when updating."),
])

model("RealtimeRoomSummary", "One row of the room browser: no join code and no roster.", [
    field("id", GUID, "Room id."),
    field("gameSlug", STR, "The game the room belongs to."),
    field("name", STR, "The room's display name.", opt=True),
    field("hostUsername", STR, "The host's display name."),
    field("status", STR, "Open, or Playing for a running match that takes players mid-match."),
    field("players", INT, "Seats currently held."),
    field("capacity", INT, "Total seats."),
    field("freeSeats", INT, "Seats still free."),
    field("metadata", JSON, "The room's opaque per-game metadata."),
    field("createdAt", TIME, "When the room was created."),
    field("openedAt", TIME, "When the room was opened.", opt=True),
    field("startedAt", TIME, "When the match started, for a running match.", opt=True),
    field("joinInProgress", BOOL, "Whether the room takes players mid-match."),
])

model("RealtimeInvite", "An invitation to a realtime room.", [
    field("id", GUID, "Invite id."),
    field("roomId", GUID, "The room invited to."),
    field("gameSlug", STR, "The room's game."),
    field("fromUserId", GUID, "Who sent it."),
    field("fromUsername", STR, "The sender's display name.", opt=True),
    field("toUserId", GUID, "Who it was sent to."),
    field("status", STR, "Invite status (pending, accepted, declined, ...)."),
    field("createdAt", TIME, "When it was sent."),
    field("notified", BOOL, "On a newly sent invite: whether the invitee's notification reached a live connection. Unset when listing.", opt=True),
])

model("RealtimeMatchmakingTicket", "The matchmaking ticket a room entered as a party (the game's GameMatchmakingDto).", [
    field("ticketId", GUID, "Ticket id."),
    field("status", STR, "Ticket status."),
    field("sessionId", GUID, "The game session once matched.", opt=True),
    field("waitedSeconds", INT, "Seconds the ticket has waited."),
    field("searchEloBand", DOUBLE, "Current rating band of the search."),
    field("maxWaitSeconds", INT, "Longest the ticket will wait."),
])

request("RealtimeCreateRoomRequest", "Creates a room hosted by the caller.", [
    field("gameSlug", STR, "The game; required with an account token, ignored (must match if sent) with a launch token.", opt=True),
    field("teamCount", INT, "Number of teams."),
    field("seatsPerTeam", INT, "Seats on each team."),
    field("backfillAfterSeconds", INT, "Seconds after opening before AI backfill and auto-start; server default when unset.", opt=True),
    field("metadata", JSON, "Opaque per-game metadata (size-limited per game).", opt=True),
    field("aiPlayers", INT, "AI players seated immediately (default 0).", opt=True),
    field("name", STR, "Display name.", opt=True),
    field("isVisible", BOOL, "List the room in the browser (default false).", opt=True),
    field("backfillAiPlayers", INT, "Most empty seats the start-time backfill gives to AI; unset fills them all, 0 none.", opt=True),
    field("joinInProgress", BOOL, "Keep taking players after the match starts (default false).", opt=True),
    field("alliesMayJoin", BOOL, "Let seated players' guild mates drop in, even when private or running (default false).", opt=True),
])

request("RealtimeUpdateRoomRequest",
        "A host's partial update. Every member left unset is left alone (null means the same), so nothing here "
        "is cleared with null: the name is cleared with an empty string and the backfill cap with backfillAllEmptySeats.", [
    field("name", STR, "New display name; an empty string clears it.", opt=True),
    field("isVisible", BOOL, "List or unlist the room.", opt=True),
    field("metadata", JSON, "Replaces the room's metadata.", opt=True),
    field("expectedRevision", INT, "Compare-and-swap: the revision you read. A concurrent edit answers 409 instead of one change vanishing. Unset opts out.", opt=True),
    field("backfillAiPlayers", INT, "New backfill cap (before the match only).", opt=True),
    field("backfillAllEmptySeats", BOOL, "true goes back to backfilling every empty seat (before the match only).", opt=True),
    field("joinInProgress", BOOL, "Start or stop taking players mid-match.", opt=True),
    field("alliesMayJoin", BOOL, "Start or stop letting guild mates drop in.", opt=True),
])

request("RealtimeJoinByCodeRequest", "Joins a room by the code its host shared.", [
    field("joinCode", STR, "The room's join code."),
])

request("RealtimeAllyJoinRequest", "Redeems a drop-in ticket.", [
    field("ticket", STR, "The ticket Guilds().JoinMember issued."),
])

model("RealtimeAlly", "A player seated beside a guild mate. Also the payload of the realtime socket's ally-joined and ally-left frames.", [
    field("participantId", GUID, "The seat taken."),
    field("userId", GUID, "The player who dropped in."),
    field("alliedWithUserId", GUID, "The guild mate they joined."),
    field("guildId", GUID, "The guild they share.", opt=True),
])

model("RealtimeAllyJoinResult", "The room after dropping in.", [
    field("room", "RealtimeRoom", "The room."),
    field("ally", "RealtimeAlly", "The seat taken and who it is beside."),
])

request("RealtimeCreateInviteRequest", "Invites a friend to a room.", [
    field("toUserId", GUID, "The friend to invite."),
])

request("RealtimeQuickJoinRequest", "Takes a seat in the first room that qualifies. Every filter given must hold.", [
    field("gameSlug", STR, "The game; required with an account token.", opt=True),
    field("seats", INT, "Seats to take; only 1 is accepted (400 otherwise).", opt=True),
    field("teamCount", INT, "Only rooms with exactly this many teams.", opt=True),
    field("seatsPerTeam", INT, "Only rooms with exactly this many seats per team.", opt=True),
    field("metadata", JSON, "A JSON object: every top-level property must be present in the room's metadata with an equal value.", opt=True),
    field("includeInProgress", BOOL, "Also consider listed running matches that take players mid-match, after rooms still filling.", opt=True),
])

request("RealtimeSeatAssignment", "Moves one participant to a seat.", [
    field("participantId", GUID, "The participant to move."),
    field("team", INT, "Team index, 0-based."),
    field("slot", INT, "Seat index within the team, 0-based."),
])

request("RealtimeSetSeatsRequest", "The host's seat rearrangement.", [
    field("seats", LIST("RealtimeSeatAssignment"), "The new seat of each participant moved."),
])

request("RealtimeSubmitResultRequest", "The host's match result; closes the room.", [
    field("teamScores", LIST(INT), "One score per team (clamped to 0..50)."),
    field("metadata", JSON, "Opaque per-game result metadata.", opt=True),
])

# ---------------------------------------------------------------------------------------------
# Operations
# ---------------------------------------------------------------------------------------------

ROOM = {"roomId": ("RoomId", "The room's id.")}
INVITE = {"inviteId": ("InviteId", "The invite's id.")}

op("realtime.createRoom", "POST", "realtime/rooms", client="RealtimeRooms", cred="client", fn="CreateRoom",
   doc="Creates a room hosted by the caller, seating any requested AI players at once. 409 active_room_elsewhere while the caller is connected to another room.",
   body="RealtimeCreateRoomRequest", returns="RealtimeRoom")

op("realtime.browseRooms", "GET", "realtime/rooms", client="RealtimeRooms", cred="client", fn="BrowseRooms",
   doc="Lists a game's open, listed rooms that still have a seat (and, with includeInProgress, running matches that take players). Rows carry no join code or roster.",
   params=[q("gameSlug", STR, "The game; required with an account token."),
           q("limit", INT, "Most rows to return (1-50; 50 when unset)."),
           q("includeInProgress", BOOL, "Also list running matches with a vacant seat.")],
   returns=LIST("RealtimeRoomSummary"))

op("realtime.joinByCode", "POST", "realtime/rooms/join-by-code", client="RealtimeRooms", cred="client", fn="JoinByCode",
   doc="Takes a seat in the room whose code the host shared, even an unlisted or unopened one. Rate limited (429).",
   body="RealtimeJoinByCodeRequest", returns="RealtimeRoom")

op("realtime.allyJoin", "POST", "realtime/rooms/{roomId}/ally-join", client="RealtimeRooms", cred="client", fn="AllyJoin",
   doc="Drops in beside a guild mate with a ticket from Guilds().JoinMember, even in a private or running room. The ticket is spent whatever the answer: 403 ally_ticket_invalid or allies_not_allowed, 409 room_full.",
   path_docs=ROOM, body="RealtimeAllyJoinRequest", returns="RealtimeAllyJoinResult")

op("realtime.crewJoin", "POST", "realtime/rooms/{roomId}/crew-join", client="RealtimeRooms", cred="client", fn="CrewJoin",
   doc="Seats an AI Crew member on its owner's team; call it launch-scoped with a crew token (Crew().CreateSession). 403 not_crew, crew_owner_absent or agents_not_allowed, 409 room_full.",
   path_docs=ROOM, returns="RealtimeRoom")

op("realtime.matchmakeRoom", "POST", "realtime/rooms/{roomId}/matchmake", client="RealtimeRooms", cred="client", fn="MatchmakeRoom",
   doc="Host only: enters the lobby's whole roster into matchmaking as one party. 409 unless the room is a lobby.",
   path_docs=ROOM,
   params=[q("queue", STR, "The queue to join."),
           q("queues", STR, "Several queues to join at once.", repeat=True)],
   returns="RealtimeMatchmakingTicket")

op("realtime.updateRoom", "PATCH", "realtime/rooms/{roomId}", client="RealtimeRooms", cred="client", fn="UpdateRoom",
   doc="Host only: renames, lists or unlists, replaces metadata or changes backfill and join-in-progress. 409 when expectedRevision is stale or the change is not allowed in the room's state.",
   path_docs=ROOM, body="RealtimeUpdateRoomRequest", returns="RealtimeRoom")

op("realtime.getJoinedRooms", "GET", "realtime/rooms/joined", client="RealtimeRooms", cred="client", fn="GetJoinedRooms",
   doc="Lists every room the caller holds a seat in (worlds included), newest first.",
   params=[q("gameSlug", STR, "Only rooms of this game.")],
   returns=LIST("RealtimeRoom"))

op("realtime.getMyRoom", "GET", "realtime/rooms/mine", client="RealtimeRooms", cred="client", fn="GetMyRoom",
   doc="Reads the caller's active room; 404 when they are not in one.",
   returns="RealtimeRoom")

op("realtime.getInvites", "GET", "realtime/rooms/invites", client="RealtimeRooms", cred="client", fn="GetInvites",
   doc="Lists the caller's pending room invites for rooms still accepting players, newest first.",
   returns=LIST("RealtimeInvite"))

op("realtime.acceptInvite", "POST", "realtime/rooms/invites/{inviteId}/accept", client="RealtimeRooms", cred="client", fn="AcceptInvite",
   doc="Accepts an invite and takes a seat in its room.",
   path_docs=INVITE, returns="RealtimeRoom")

op("realtime.declineInvite", "POST", "realtime/rooms/invites/{inviteId}/decline", client="RealtimeRooms", cred="client", fn="DeclineInvite",
   doc="Declines an invite.",
   path_docs=INVITE)

op("realtime.quickJoin", "POST", "realtime/rooms/quick-join", client="RealtimeRooms", cred="client", fn="QuickJoin",
   doc="Takes a seat in the oldest open room matching the filters. 404 when no room qualifies; rate limited (429).",
   body="RealtimeQuickJoinRequest", returns="RealtimeRoom")

op("realtime.getRoom", "GET", "realtime/rooms/{roomId}", client="RealtimeRooms", cred="client", fn="GetRoom",
   doc="Reads a room the caller can see.",
   path_docs=ROOM, returns="RealtimeRoom")

op("realtime.createInvite", "POST", "realtime/rooms/{roomId}/invites", client="RealtimeRooms", cred="client", fn="CreateInvite",
   doc="Invites a friend to the room; notified says whether it reached them live. 403 for a non-friend, 409 when already invited or seated.",
   path_docs=ROOM, body="RealtimeCreateInviteRequest", returns="RealtimeInvite")

op("realtime.openRoom", "POST", "realtime/rooms/{roomId}/open", client="RealtimeRooms", cred="client", fn="OpenRoom",
   doc="Host only: opens the room to quick-join and starts its backfill deadline.",
   path_docs=ROOM, returns="RealtimeRoom")

op("realtime.startRoom", "POST", "realtime/rooms/{roomId}/start", client="RealtimeRooms", cred="client", fn="StartRoom",
   doc="Host only: starts the match now, backfilling empty seats with AI up to the cap. Starting a running room returns it unchanged.",
   path_docs=ROOM, returns="RealtimeRoom")

op("realtime.leaveRoom", "POST", "realtime/rooms/{roomId}/leave", client="RealtimeRooms", cred="client", fn="LeaveRoom",
   doc="Gives up the caller's seat and returns the room as it now stands.",
   path_docs=ROOM, returns="RealtimeRoom")

op("realtime.setSeats", "POST", "realtime/rooms/{roomId}/seats", client="RealtimeRooms", cred="client", fn="SetSeats",
   doc="Host only: rearranges seats before the match.",
   path_docs=ROOM, body="RealtimeSetSeatsRequest", returns="RealtimeRoom")

op("realtime.submitResult", "POST", "realtime/rooms/{roomId}/result", client="RealtimeRooms", cred="client", fn="SubmitResult",
   doc="Host only: submits the match result, which closes the room. 409 unless the match is in progress.",
   path_docs=ROOM, body="RealtimeSubmitResultRequest", returns="RealtimeRoom")
