"""Payloads of the voice WebSocket's events (ws/v1/voice, VoiceRelayWebSocketHandler.cs and
spec/voice-protocol.html). The relay sends them as {"event": "voice.<name>", "data": {...}}; they are
anonymous objects in the backend, not REST DTOs, so they live here rather than in voice.py.
FStarhermitVoiceConnection decodes them."""
from dsl import *

model("VoiceSocketParticipant", "A participant as the voice socket describes them (roster and joins).", [
    field("userId", GUID, "The participant's account id."),
    field("muted", BOOL, "Their own mute."),
    field("serverMuted", BOOL, "A mute the room's host imposed, which they cannot lift."),
])

model("VoiceRosterEvent", "voice.roster: everyone connected to the room, sent to a connection right after it joins.", [
    field("roomId", GUID, "The room."),
    field("participants", LIST("VoiceSocketParticipant"), "Everyone currently connected."),
])

model("VoiceParticipantJoinedEvent", "voice.participant_joined: someone connected (or reconnected within the grace period).", [
    field("roomId", GUID, "The room."),
    field("userId", GUID, "Who joined."),
    field("muted", BOOL, "Their own mute."),
    field("serverMuted", BOOL, "The host's mute of them."),
])

model("VoiceParticipantEvent", "voice.participant_left and voice.participant_away (v2): a departure, or a dropped connection whose seat is held.", [
    field("roomId", GUID, "The room."),
    field("userId", GUID, "Who left or dropped."),
])

model("VoiceMuteChangedEvent", "voice.mute_changed: a participant changed their own mute.", [
    field("roomId", GUID, "The room."),
    field("userId", GUID, "Who changed it."),
    field("muted", BOOL, "The new state."),
])

model("VoiceDeafenedEvent", "voice.deafened: a participant stopped or resumed listening.", [
    field("roomId", GUID, "The room."),
    field("userId", GUID, "Who changed it."),
    field("deafened", BOOL, "The new state."),
])

model("VoiceSpeakingEvent", "voice.speaking: a transient talking hint, rate limited per sender.", [
    field("roomId", GUID, "The room."),
    field("userId", GUID, "Who is (not) speaking."),
    field("speaking", BOOL, "The hint."),
])

model("VoiceRtcEvent", "voice.rtc: WebRTC signaling addressed to the caller by another participant. The payload is opaque to the server.", [
    field("roomId", GUID, "The room."),
    field("from", GUID, "The sender.", name="FromUserId"),
    field("payload", JSON, "The signaling document (offer, answer or ICE candidate)."),
])

model("VoiceUdpOffer", "The authenticated UDP transport offered to one v2 connection. connectionId and key are fresh per WebSocket connection and are never logged.", [
    field("host", STR, "UDP host to send to."),
    field("port", INT, "UDP port."),
    field("connectionId", STR, "Base64 of the 8-byte connection id."),
    field("key", STR, "Base64 of the 32-byte AES-256-GCM key."),
])

model("VoiceSessionEvent", "voice.session (v2 only): what this connection negotiated, sent right after voice.roster.", [
    field("proto", INT, "Protocol version, 2."),
    field("frameMs", INT, "Frame duration in milliseconds (20)."),
    field("codecs", LIST(INT), "Codec numbers the relay understands (0..3)."),
    field("graceSeconds", INT, "How long a dropped connection's seat is held."),
    field("pingIntervalMs", INT, "How often the client should ping."),
    field("udp", "VoiceUdpOffer", "The UDP transport, unset when the relay has it off.", opt=True),
])

model("VoiceUplinkEvent", "voice.uplink (v2, every 2 s while the connection sends audio): how the caller's uplink fared.", [
    field("received", INT, "Frames that arrived in the window."),
    field("lost", INT, "Frames missing by sequence."),
    field("dropped", INT, "Frames refused by the packet budget."),
])
