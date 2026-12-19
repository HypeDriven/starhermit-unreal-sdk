"""Voice rooms (VoiceController, spec/voice.html). A room is anchored to a chat conversation; only its
members may create, list, join or close rooms. Audio and the voice.* events flow over ws/v1/voice
(FStarhermitVoiceConnection); those events carry their own small payloads, not VoiceRoom."""
from dsl import *


model("VoiceParticipant", "A participant currently in a voice room.", [
    field("userId", GUID, "The participant's account id."),
    field("username", STR, "The participant's username."),
    field("isMuted", BOOL, "The participant's own mute (the host's server mute is not reported here)."),
    field("isConnected", BOOL, "Whether the participant has a live voice socket."),
    field("joinedAt", TIME, "When they joined."),
    field("isCrew", BOOL, "Whether this is an AI Crew member."),
    field("crewOwnerId", GUID, "The player a crew member belongs to.", opt=True),
])

model("VoiceRoom", "A voice room and its current participants.", [
    field("id", GUID, "Room id."),
    field("conversationId", GUID, "The chat conversation the room belongs to."),
    field("creatorUserId", GUID, "The room's creator (its host)."),
    field("codec", STR, "Audio codec, e.g. \"pcm\"."),
    field("status", STR, "\"Active\" or \"Closed\"."),
    field("maxParticipants", INT, "Seat limit."),
    field("createdAt", TIME, "When the room was created."),
    field("participants", LIST("VoiceParticipant"), "Participants who have not left."),
])

request("VoiceCreateRoomRequest", "Creates (or finds) a voice room for a conversation.", [
    field("conversationId", GUID, "The conversation the room belongs to."),
    field("maxParticipants", INT, "Seat limit; the server default when unset.", opt=True),
    field("codec", STR, "Audio codec; the server default when unset.", opt=True),
])

request("VoiceSetMuteRequest", "Sets a mute flag.", [
    field("muted", BOOL, "True to mute, false to unmute."),
])

ROOM = {"roomId": "The voice room's id."}

op("voice.createRoom", "POST", "voice/rooms", client="Voice", fn="CreateRoom",
   doc="Creates a voice room for a conversation the caller belongs to (201). 403 for a non-member, 400 when voice is disabled or the request is refused.",
   body="VoiceCreateRoomRequest", returns="VoiceRoom")

op("voice.joinOrCreateRoom", "POST", "voice/rooms/join-or-create", client="Voice", fn="JoinOrCreateRoom",
   doc="Joins the conversation's oldest active room with a free seat, or creates one and joins it, atomically, so members starting voice at once share a room. 403 for a non-member, 400 when refused.",
   body="VoiceCreateRoomRequest", returns="VoiceRoom")

op("voice.listRooms", "GET", "voice/rooms", client="Voice", fn="ListRooms",
   doc="Lists a conversation's active voice rooms, newest first; 403 for a non-member.",
   params=[q("conversationId", GUID, "The conversation.", opt=False)], returns=LIST("VoiceRoom"))

op("voice.getRoom", "GET", "voice/rooms/{roomId}", client="Voice", fn="GetRoom", path_docs=ROOM,
   doc="Reads a voice room's current state. 404 when unknown, 403 for a non-member of its conversation.",
   returns="VoiceRoom")

op("voice.joinRoom", "POST", "voice/rooms/{roomId}/join", client="Voice", fn="JoinRoom", path_docs=ROOM,
   doc="Joins a voice room; call before opening the voice socket. 403 for a non-member; 400 when the room is unknown, closed or full, or voice is disabled.",
   returns="VoiceRoom")

op("voice.leaveRoom", "POST", "voice/rooms/{roomId}/leave", client="Voice", fn="LeaveRoom", path_docs=ROOM,
   doc="Leaves a voice room; succeeds even when the caller was not in it.")

op("voice.setMute", "POST", "voice/rooms/{roomId}/mute", client="Voice", fn="SetMute", path_docs=ROOM,
   doc="Sets the caller's own mute (also available over the voice socket); 404 when the caller is not in the room.",
   body="VoiceSetMuteRequest")

op("voice.setServerMute", "POST", "voice/rooms/{roomId}/participants/{targetUserId}/server-mute", client="Voice",
   fn="SetServerMute", path_docs={"roomId": "The voice room's id.", "targetUserId": "The participant to mute."},
   doc="Mutes or unmutes a participant as the room's host; the participant cannot lift it. 403 unless the caller created the room, 404 when the room or participant is unknown.",
   body="VoiceSetMuteRequest")

op("voice.closeRoom", "POST", "voice/rooms/{roomId}/close", client="Voice", fn="CloseRoom", path_docs=ROOM,
   doc="Closes a voice room. 403 unless the caller created it, 400 when it is unknown.")
