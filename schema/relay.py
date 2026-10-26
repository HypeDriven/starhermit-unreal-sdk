"""Peer relays (RelayController, spec/relay.html). Every relay is bound to exactly one game session or
realtime room, whose roster authorizes joins and sockets; payloads flow over ws/v1/relay
(FStarhermitRelayConnection). The controller returns the RelaySession entity itself."""
from dsl import *


model("RelayParticipant", "A participant row of a relay (current and departed).", [
    field("id", GUID, "Participant row id."),
    field("sessionId", GUID, "The relay it belongs to."),
    field("userId", GUID, "The participant's account id."),
    field("connectionId", STR, "The live socket's connection id, when connected.", opt=True),
    field("joinedAt", TIME, "When they joined."),
    field("leftAt", TIME, "When they left; zero while still in.", opt=True),
    field("status", STR, "e.g. \"Connected\" or \"Disconnected\"."),
])

model("RelaySession", "A peer relay bound to one match.", [
    field("id", GUID, "Relay id."),
    field("titleId", GUID, "The catalog title (or, for a launch token, the game's id) it counts against."),
    field("creatorUserId", GUID, "Who created it."),
    field("gameSessionId", GUID, "The game session it serves, when bound to one.", opt=True),
    field("realtimeRoomId", GUID, "The realtime room it serves, when bound to one.", opt=True),
    field("isBound", BOOL, "Whether it is bound to a match (always true for a relay created now)."),
    field("maxParticipants", INT, "Participant limit."),
    field("currentParticipantCount", INT, "Participants currently in it."),
    field("status", STR, "\"Active\" or \"Closed\"."),
    field("createdAt", TIME, "When it was created."),
    field("closedAt", TIME, "When it was closed; zero while active.", opt=True),
    field("participants", LIST("RelayParticipant"), "Participant rows, departed ones included (empty in a create answer)."),
])

request("RelayCreateSessionRequest", "Creates a relay; set exactly one of gameSessionId and realtimeRoomId.", [
    field("titleId", GUID, "The catalog title (with a launch token, the game's own id)."),
    field("maxParticipants", INT, "Participant limit; the server default when unset.", opt=True),
    field("gameSessionId", GUID, "The game session whose roster authorizes the relay.", opt=True),
    field("realtimeRoomId", GUID, "The realtime room whose roster authorizes the relay.", opt=True),
])

SESSION = {"sessionId": "The relay's id."}

op("relay.listSessions", "GET", "relay", client="Relay", cred="client", fn="ListSessions",
   doc="Lists a title's active relays whose bound match the caller is in.",
   params=[q("titleId", GUID, "The catalog title.", opt=False)], returns=LIST("RelaySession"))

op("relay.createSession", "POST", "relay", client="Relay", cred="client", fn="CreateSession",
   doc="Creates a relay bound to a match the caller is in (201). 403 when the caller is not in the match or out of token scope, 409 when the binding is invalid or the title's cap is reached, 503 when relays are disabled.",
   body="RelayCreateSessionRequest", returns="RelaySession")

op("relay.getSession", "GET", "relay/{sessionId}", client="Relay", cred="client", fn="GetSession", path_docs=SESSION,
   doc="Reads one relay; 404 when unknown or when the caller is not in its bound match.", returns="RelaySession")

op("relay.joinSession", "POST", "relay/{sessionId}/join", client="Relay", cred="client", fn="JoinSession", path_docs=SESSION,
   doc="Joins a relay. 403 when the caller is not in the bound match, 409 when it is inactive, full or already joined, 503 when relays are disabled.",
   returns="RelaySession")

op("relay.closeSession", "POST", "relay/{sessionId}/close", client="Relay", cred="client", fn="CloseSession", path_docs=SESSION,
   doc="Closes a relay. 403 unless the caller created it (or it is outside a launch token's game), 404 when unknown.")
