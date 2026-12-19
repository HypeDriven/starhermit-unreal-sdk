"""AI Crew (CrewController, spec/ai-crew.html): the AI players an account owns, their pictures, and the
tokens that bring one into a game. Every read and write is the owner's own; another player's crew
member is a 404.

A crew token is a launch token whose subject is the crew member. To act as one, give it to a client
of its own (GetCredentials().SetLaunchToken(Slug, Token)) and use that client's launch-scoped calls
and sockets, starting with RealtimeRooms().WithLaunchToken(Slug).CrewJoin."""
from dsl import *


CREW = {"id": ("CrewId", "The crew member's id.")}

model("CrewMember", "One of the caller's AI Crew members.", [
    field("id", GUID, "Crew member id."),
    field("nickname", STR, "Name, unique among the owner's crew."),
    field("prompt", STR, "Personality prompt; private to the owner."),
    field("voice", JSON, "Voice settings, a document the clients own."),
    field("runner", STR, "local (the owner's machine runs the agent) or hosted (the platform does)."),
    field("createdAt", TIME, "When it was created."),
    field("updatedAt", TIME, "When it was last changed."),
    field("avatarUpdatedAt", TIME, "When its picture last changed; unset without one.", opt=True),
])

model("CrewSession", "A crew member's credential in one game.", [
    field("token", STR, "The crew token: a launch token whose subject is the crew member. Treat it as a secret."),
    field("expiresIn", INT, "Seconds until it expires; the owner mints another, it cannot renew itself."),
    field("crewId", GUID, "The crew member."),
    field("userId", GUID, "The account id the crew member is seated as."),
    field("displayName", STR, "How it is shown, e.g. \"Nova (crew of Al)\"."),
    field("gameSlug", STR, "The game the token is for."),
])

model("CrewBillingStoppedEvent", "crew_billing_stopped on the chat socket: a hosted crew member stopped because its owner ran out of Plucks.", [
    field("crewId", GUID, "The crew member."),
    field("sessionId", GUID, "The play session that ended."),
    field("reason", STR, "Why, e.g. balance."),
])

request("CrewCreateRequest", "Creates a crew member.", [
    field("nickname", STR, "1 to 32 characters."),
    field("prompt", STR, "Personality prompt, at most 8000 characters.", opt=True),
    field("voice", JSON, "Any JSON object, at most 4 KB.", opt=True),
    field("runner", STR, "local (default) or hosted.", opt=True),
])

request("CrewUpdateRequest", "Changes a crew member; a member left unset is left alone.", [
    field("nickname", STR, "New name.", opt=True),
    field("prompt", STR, "New prompt.", opt=True),
    field("voice", JSON, "New voice document.", opt=True),
    field("runner", STR, "local or hosted.", opt=True),
])

request("CrewSessionRequest", "Names the game a crew member is joining.", [
    field("gameSlug", STR, "The game's slug."),
])

op("crew.list", "GET", "me/crew", client="Crew", fn="List",
   doc="Lists the caller's crew members.", returns=LIST("CrewMember"))

op("crew.create", "POST", "me/crew", client="Crew", fn="Create",
   doc="Creates a crew member (201). 409 at the per-account limit or for a name already used, 422 for an unusable name, prompt, voice or runner.",
   body="CrewCreateRequest", returns="CrewMember")

op("crew.get", "GET", "me/crew/{id}", client="Crew", fn="Get",
   doc="Reads one of the caller's crew members.", path_docs=CREW, returns="CrewMember")

op("crew.update", "PATCH", "me/crew/{id}", client="Crew", fn="Update",
   doc="Changes a crew member.", path_docs=CREW, body="CrewUpdateRequest", returns="CrewMember")

op("crew.delete", "DELETE", "me/crew/{id}", client="Crew", fn="Delete",
   doc="Deletes a crew member and ends its tokens.", path_docs=CREW)

op("crew.setAvatar", "PUT", "me/crew/{id}/avatar", client="Crew", fn="SetAvatar",
   doc="Replaces the picture. Send image/png, square, at most 512 pixels and 1 MB (413, 415 or 422 otherwise).",
   path_docs=CREW, body=BYTES, body_doc="The PNG file.")

op("crew.clearAvatar", "DELETE", "me/crew/{id}/avatar", client="Crew", fn="ClearAvatar",
   doc="Removes the picture, going back to the generated default.", path_docs=CREW)

op("crew.getAvatar", "GET", "crew/{id}/avatar", client="Crew", fn="GetAvatar", cred="none",
   doc="Downloads a crew member's picture, or a generated default. Anonymous.",
   path_docs=CREW, returns=BYTES)

op("crew.createSession", "POST", "me/crew/{id}/session", client="Crew", fn="CreateSession",
   doc="Mints a crew token for one game. Needs the owner's own session (403 for a launch or crew token); access to the game is checked as the owner's.",
   path_docs=CREW, body="CrewSessionRequest", returns="CrewSession")
