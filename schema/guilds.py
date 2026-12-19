"""Guilds (GuildsController, spec/guilds.html): the guild, its roster and roles, its logo, friends-only
invites, and dropping in beside a guild mate. Changes are pushed on the chat socket
(FStarhermitChatConnection: guild_invite, guild_member_joined, ...); these routes are the truth.

A caller outside a guild gets 404 for one that does not exist and 403 for one that does. Writes
share one per-account rate (429)."""
from dsl import *


GUILD = {"id": ("GuildId", "The guild's id.")}
MEMBER = {"id": ("GuildId", "The guild's id."), "userId": ("UserId", "The member's account id.")}
INVITE = {"inviteId": ("InviteId", "The invite's id.")}

model("GuildMember", "One member of a guild.", [
    field("userId", GUID, "The member's account id."),
    field("displayName", STR, "The name to show."),
    field("role", STR, "owner, officer or member."),
    field("joinedAt", TIME, "When they joined."),
])

model("Guild", "A guild. Any signed-in player may read its name, tag and size; only members see the roster.", [
    field("id", GUID, "Guild id."),
    field("name", STR, "Name, unique ignoring case."),
    field("tag", STR, "Short tag, 2 to 5 letters or digits.", opt=True),
    field("createdAt", TIME, "When it was created."),
    field("logoUpdatedAt", TIME, "When the logo last changed; unset without one.", opt=True),
    field("memberCount", INT, "Number of members."),
    field("myRole", STR, "The caller's role; empty when they are not a member.", opt=True),
    field("members", LIST("GuildMember"), "The roster; empty for a caller who is not a member.", opt=True),
])

model("GuildSummary", "What an invite shows of a guild.", [
    field("id", GUID, "Guild id."),
    field("name", STR, "Name."),
    field("tag", STR, "Short tag.", opt=True),
    field("logoUpdatedAt", TIME, "When the logo last changed; unset without one.", opt=True),
    field("memberCount", INT, "Number of members."),
])

model("GuildInviteSender", "Who sent a guild invite.", [
    field("userId", GUID, "The sender's account id."),
    field("displayName", STR, "The name to show."),
])

model("GuildInvite", "A pending invite into a guild. Also the payload of the chat socket's guild_invite event.", [
    field("id", GUID, "Invite id."),
    field("guild", "GuildSummary", "The guild."),
    field("from", "GuildInviteSender", "Who sent it."),
    field("createdAt", TIME, "When it was sent."),
])

model("GuildPresence", "A guild mate who is in a room now, as their privacy allows the caller to see.", [
    field("userId", GUID, "The guild mate."),
    field("displayName", STR, "The name to show."),
    field("gameSlug", STR, "The game they are in."),
    field("roomId", GUID, "The room they sit in."),
    field("joinable", BOOL, "Whether JoinMember would seat the caller beside them now."),
])

model("GuildJoin", "A drop-in ticket: launch the game, then redeem it with RealtimeRooms().AllyJoin.", [
    field("gameSlug", STR, "The game to launch."),
    field("roomId", GUID, "The room to join."),
    field("ticket", STR, "Single-use ticket for this player, room and ally. Treat it as a secret."),
    field("expiresIn", INT, "Seconds until it expires."),
])

model("GuildMembershipEvent", "guild_member_joined and guild_member_left on the chat socket.", [
    field("guildId", GUID, "The guild."),
    field("userId", GUID, "Who joined or left."),
    field("reason", STR, "left or kicked; empty for a join.", opt=True),
])

request("GuildCreateRequest", "Creates a guild.", [
    field("name", STR, "2 to 32 characters."),
    field("tag", STR, "2 to 5 ASCII letters or digits.", opt=True),
])

request("GuildUpdateRequest", "Renames a guild or changes its tag; a member left unset is left alone.", [
    field("name", STR, "New name.", opt=True),
    field("tag", STR, "New tag; an empty string clears it.", opt=True),
])

request("GuildRoleRequest", "A member's new role.", [
    field("role", STR, "officer or member; ownership moves with TransferOwnership."),
])

request("GuildUserRequest", "Names a player.", [
    field("userId", GUID, "The player's account id."),
])

op("guilds.create", "POST", "guilds", client="Guilds", fn="Create",
   doc="Creates a guild owned by the caller (201). 409 when the caller is already in a guild or the name is taken, 422 for an unusable name or tag.",
   body="GuildCreateRequest", returns="Guild")

op("guilds.get", "GET", "guilds/{id}", client="Guilds", fn="Get",
   doc="Reads a guild; the roster and the caller's role are filled for its members only.",
   path_docs=GUILD, returns="Guild")

op("guilds.getMine", "GET", "me/guild", client="Guilds", fn="GetMine",
   doc="Reads the caller's own guild; 404 when they are in none.",
   returns="Guild")

op("guilds.update", "PATCH", "guilds/{id}", client="Guilds", fn="Update",
   doc="Owner or officer: renames the guild or changes its tag. 409 when the name is taken, 422 for an unusable name or tag.",
   path_docs=GUILD, body="GuildUpdateRequest", returns="Guild")

op("guilds.delete", "DELETE", "guilds/{id}", client="Guilds", fn="Delete",
   doc="Owner: deletes the guild.", path_docs=GUILD)

op("guilds.getLogo", "GET", "guilds/{id}/logo", client="Guilds", fn="GetLogo", cred="none",
   doc="Downloads the guild's logo PNG, or a generated default. Anonymous; 404 only for a guild that does not exist.",
   path_docs=GUILD, returns=BYTES)

op("guilds.setLogo", "PUT", "guilds/{id}/logo", client="Guilds", fn="SetLogo",
   doc="Owner or officer: replaces the logo. Send image/png, square, at most 512 pixels and 1 MB (413, 415 or 422 otherwise).",
   path_docs=GUILD, body=BYTES, body_doc="The PNG file.")

op("guilds.clearLogo", "DELETE", "guilds/{id}/logo", client="Guilds", fn="ClearLogo",
   doc="Owner or officer: removes the logo, going back to the generated default.", path_docs=GUILD)

op("guilds.leave", "POST", "guilds/{id}/leave", client="Guilds", fn="Leave",
   doc="Leaves the guild. The owner leaves only as its last member, which deletes it; otherwise 409 until ownership moves.",
   path_docs=GUILD)

op("guilds.removeMember", "DELETE", "guilds/{id}/members/{userId}", client="Guilds", fn="RemoveMember",
   doc="Removes a member: an officer removes plain members, the owner anyone else. 403 when the caller's role does not allow it.",
   path_docs=MEMBER)

op("guilds.setRole", "PUT", "guilds/{id}/members/{userId}/role", client="Guilds", fn="SetRole",
   doc="Owner: makes a member an officer or a plain member again.",
   path_docs=MEMBER, body="GuildRoleRequest", returns="Guild")

op("guilds.transferOwnership", "POST", "guilds/{id}/owner", client="Guilds", fn="TransferOwnership",
   doc="Owner: hands the guild to another member, becoming an officer.",
   path_docs=GUILD, body="GuildUserRequest", returns="Guild")

op("guilds.invite", "POST", "guilds/{id}/invites", client="Guilds", fn="Invite",
   doc="Any member: invites a friend who is in no guild. 201, or 200 with the invite already waiting. 403 for a non-friend, 409 when they are in a guild or this one is full.",
   path_docs=GUILD, body="GuildUserRequest", returns="GuildInvite")

op("guilds.getGuildInvites", "GET", "guilds/{id}/invites", client="Guilds", fn="GetGuildInvites",
   doc="Owner or officer: lists the guild's pending invites.",
   path_docs=GUILD, returns=LIST("GuildInvite"))

op("guilds.cancelInvite", "DELETE", "guilds/{id}/invites/{inviteId}", client="Guilds", fn="CancelInvite",
   doc="Cancels a pending invite: its sender, an officer or the owner.",
   path_docs={**GUILD, **INVITE})

op("guilds.getMyInvites", "GET", "me/guild-invites", client="Guilds", fn="GetMyInvites",
   doc="Lists the guild invites waiting for the caller.",
   returns=LIST("GuildInvite"))

op("guilds.acceptInvite", "POST", "guild-invites/{inviteId}/accept", client="Guilds", fn="AcceptInvite",
   doc="Joins the guild and cancels the caller's other guild invites. 409 when already in a guild or this one is full.",
   path_docs=INVITE, returns="Guild")

op("guilds.declineInvite", "POST", "guild-invites/{inviteId}/decline", client="Guilds", fn="DeclineInvite",
   doc="Declines an invite.", path_docs=INVITE)

op("guilds.getPresence", "GET", "guilds/{id}/presence", client="Guilds", fn="GetPresence",
   doc="Members only: lists guild mates who are in a room now and whether each can be joined. Not pushed; poll it.",
   path_docs=GUILD, returns=LIST("GuildPresence"))

op("guilds.joinMember", "POST", "guilds/{id}/members/{userId}/join", client="Guilds", fn="JoinMember",
   doc="Issues a short-lived ticket to drop in beside a guild mate, private rooms included. 404 when the caller cannot see them in a game, 409 when their room takes no allies now.",
   path_docs=MEMBER, returns="GuildJoin")
