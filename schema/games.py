"""Authoritative (scripted and container) games: GamesController, GameDiagnosticsController and
GameWebhooksController.

Every games/{slug} route is answered as a missing game (404) for a disabled game the caller does
not own, launch tokens included (GameScopeMiddleware); games/{slug}/server/ is exempt. A launch
token reaches every games/{slug}/ route, so player routes carry the Game client's credential;
the owner's tools (diagnostics, webhooks) and the cross-game inbox take the account session."""
from dsl import *


# ---- Game info, tokens --------------------------------------------------------------------------

model("GamePlayer", "A player as a game session names them.", [
    field("userId", GUID, "The player's account id."),
    field("username", STR, "The player's username."),
])

model("GamePlayerStanding", "The caller's standing in one game.", [
    field("userId", GUID, "The caller's account id."),
    field("elo", DOUBLE, "Current elo rating."),
    field("wins", INT64, "Matches won."),
    field("losses", INT64, "Matches lost."),
    field("draws", INT64, "Matches drawn."),
    field("activeSessionCount", INT, "Sessions the caller is currently playing in this game."),
])

model("GameInfo", "A game's metadata and the caller's standing in it.", [
    field("slug", STR, "The game's slug."),
    field("name", STR, "Display name."),
    field("enabled", BOOL, "Whether the game's server logic is enabled."),
    field("leaderboardId", GUID, "The platform's elo leaderboard for the game, when it has one.", opt=True),
    field("maxConcurrentSessionsPerPlayer", INT, "How many active sessions one player may hold in this game."),
    field("replaysEnabled", BOOL, "Whether replays are recorded; when false the replay routes answer 404."),
    field("me", "GamePlayerStanding", "The caller's standing."),
    field("buildId", STR, "Identifies the server logic build the client is talking to."),
])

model("GameLaunchToken", "A game-scoped launch token: fenced to this game's surface (see GameScopeMiddleware).", [
    field("token", STR, "The bearer token."),
    field("expiresInSeconds", INT, "Lifetime of the token in seconds."),
])

model("GameServerToken", "A dedicated/container server's own credential for calling the platform.", [
    field("token", STR, "The bearer token."),
    field("expiresInSeconds", INT, "Lifetime of the token in seconds."),
])

op("games.getInfo", "GET", "games/{slug}", client="Game", fn="GetInfo", cred="client",
   doc="Reads the game's metadata and the caller's standing in it. 404 for an unknown game, or a disabled one the caller does not own.",
   returns="GameInfo")

op("games.acquireLaunchToken", "POST", "games/{slug}/launch-token", client="Game", fn="AcquireLaunchToken", cred="client",
   doc="Mints a launch token scoped to this game. A launch token may renew itself, but only until the renewal chain's ceiling (403: sign in again); 402 purchase_required (with the price on the error) for a game priced in Plucks the caller has not bought, 403 for a suspended account, 404 for a missing or disabled game.",
   returns="GameLaunchToken")

op("gameServer.authenticate", "POST", "games/{slug}/server/token", client="GameServer", fn="Authenticate", cred="none",
   doc="Exchanges the deployment's refresh key for a server token. Anonymous by design; 403 when the key is missing or wrong.",
   params=[Param("X-Starhermit-Refresh-Key", STR, "The deployment's refresh key.", opt=False, name="RefreshKey", kind="header")],
   returns="GameServerToken")


# ---- Achievements and leaderboards --------------------------------------------------------------

model("GameAchievement", "A game's achievement with the caller's unlock state. Secret ones are hidden until unlocked.", [
    field("id", GUID, "Achievement id."),
    field("key", STR, "The key the game's server logic unlocks it by."),
    field("name", STR, "Display name."),
    field("description", STR, "Description."),
    field("icon", STR, "Icon URL.", opt=True),
    field("secret", BOOL, "Whether it is hidden until unlocked."),
    field("points", INT, "Points it is worth."),
    field("unlocked", BOOL, "Whether the caller holds it."),
    field("unlockedAt", TIME, "When the caller unlocked it.", opt=True),
])

model("GameLinkedAchievement", "One achievement the caller unlocked in another game.", [
    field("key", STR, "The achievement's key in that game."),
    field("unlockedAt", TIME, "When it was unlocked."),
])

model("GameLinkedAchievements", "The caller's unlocks in another game.", [
    field("game", STR, "The other game's slug."),
    field("hidden", BOOL, "True when the caller's achievements are private (distinct from having none)."),
    field("unlocked", LIST("GameLinkedAchievement"), "The unlocked achievements."),
])

model("GameLeaderboardDefinition", "One of a game's active owner-created leaderboards.", [
    field("id", GUID, "Leaderboard id; read its entries from the Leaderboards client."),
    field("softwareTitleId", GUID, "The catalog title, for a catalog board.", opt=True),
    field("gameDefinitionId", GUID, "The owning game, for a game board.", opt=True),
    field("key", STR, "The key the game's server logic submits scores under.", opt=True),
    field("name", STR, "Display name."),
    field("scoreType", STR, "How scores are interpreted."),
    field("sortDirection", STR, "Sort order of scores."),
    field("resetSchedule", STR, "Reset schedule, when the board resets.", opt=True),
    field("currentPeriodStartedAt", TIME, "When the current period began; unset for a board that never resets.", opt=True),
    field("nextResetAt", TIME, "When the board next starts over; unset for a board that never resets.", opt=True),
    field("minScore", DOUBLE, "Lowest accepted score.", opt=True),
    field("maxScore", DOUBLE, "Highest accepted score.", opt=True),
    field("scope", STR, "The board's scope."),
    field("region", STR, "Region, for a regional board.", opt=True),
    field("isActive", BOOL, "Whether the board is active."),
    field("createdAt", TIME, "When the board was created."),
    field("updatedAt", TIME, "When the board last changed."),
])

op("games.getAchievements", "GET", "games/{slug}/achievements", client="Game", fn="GetAchievements", cred="client",
   doc="Lists the game's achievements with the caller's unlock state. Unlocks are granted only by the game's server logic.",
   returns=LIST("GameAchievement"))

op("games.getLeaderboards", "GET", "games/{slug}/leaderboards", client="Game", fn="GetLeaderboards", cred="client-optional",
   doc="Lists the game's active owner-created leaderboards. Readable signed out. Scores are submitted only by the game's server logic.",
   returns=LIST("GameLeaderboardDefinition"))

op("games.getLinkedAchievements", "GET", "games/{slug}/linked-achievements/{otherSlug}", client="Game",
   fn="GetLinkedAchievements", cred="client",
   doc="Reads the caller's unlocked achievements in another game, so this game can open features earned there.",
   path_docs={"otherSlug": ("OtherSlug", "The other game's slug.")},
   returns="GameLinkedAchievements")


# ---- Sessions -----------------------------------------------------------------------------------

model("GameSessionSummary", "One of the caller's sessions in a game.", [
    field("sessionId", GUID, "Session id."),
    field("status", STR, "Session status, e.g. active or finished."),
    field("players", LIST("GamePlayer"), "The players."),
    field("createdAt", TIME, "When the session started."),
    field("finishedAt", TIME, "When it finished.", opt=True),
    field("myTurn", BOOL, "Whether it is the caller's turn, for a turn-based game.", opt=True),
    field("deadline", INT64, "The current turn's deadline as Unix milliseconds on the server clock.", opt=True),
    field("pausedAt", TIME, "Set while a persistent session sits paused with nobody in it; joining resumes it.", opt=True),
])

model("GameSessionDetail", "One session as a player (or the game's server) sees it.", [
    field("sessionId", GUID, "Session id."),
    field("status", STR, "Session status, e.g. active or finished."),
    field("players", LIST("GamePlayer"), "The players."),
    field("createdAt", TIME, "When the session started."),
    field("finishedAt", TIME, "When it finished.", opt=True),
    field("chatConversationId", GUID, "The session's chat conversation, when it has one.", opt=True),
    field("result", JSON, "The game-defined result document, once finished.", opt=True),
])

model("GameTransportBudget", "Per-connection limits on the game socket and the rates the session runs at.", [
    field("maxMessageBytes", INT, "Largest message accepted."),
    field("maxRealtimeInputsPerSecond", INT, "Realtime inputs accepted per second."),
    field("tickRateHz", DOUBLE, "The session's tick rate."),
    field("pacingRateHz", DOUBLE, "The session's pacing rate."),
])

model("GameSessionRecovery", "What it would take to bring a session back. Container-only fields are unset for a script game, which persists on every write.", [
    field("sessionId", GUID, "Session id."),
    field("status", STR, "Session status."),
    field("runtime", STR, "The game's runtime (script or container)."),
    field("persistent", BOOL, "Whether the session is a persistent world."),
    field("pausedAt", TIME, "When it was paused, if it is.", opt=True),
    field("pausedMillis", INT64, "How long it has been paused, in milliseconds."),
    field("snapshotBytes", INT64, "Size of the checkpoint the platform holds."),
    field("stateBudgetBytes", INT64, "The budget a checkpoint must fit."),
    field("lastSnapshotAt", TIME, "When the last checkpoint was taken.", opt=True),
    field("snapshotIntervalSeconds", DOUBLE, "How often checkpoints are taken.", opt=True),
    field("maxSnapshotPushHz", DOUBLE, "Most checkpoints accepted per second.", opt=True),
    field("maxRestoreStalenessSeconds", INT, "Oldest checkpoint a restore may use.", opt=True),
    field("maxRestores", INT, "Restores allowed within the restore window."),
    field("restoreWindowMinutes", INT, "The restore window."),
    field("restoreCount", INT, "Restores used so far."),
    field("retentionDays", INT, "How long recovery data is kept."),
    field("recoveryDataExpiresAt", TIME, "When the recovery data expires.", opt=True),
    field("transport", "GameTransportBudget", "The transport budgets the session plays under."),
])

model("GameAiSession", "A practice session just created against the platform AI seat.", [
    field("sessionId", GUID, "The new session's id."),
])

op("games.getMySessions", "GET", "games/{slug}/sessions/mine", client="Game", fn="ListMySessions", cred="client",
   doc="Lists the caller's sessions in this game.",
   returns=LIST("GameSessionSummary"))

op("games.getSession", "GET", "games/{slug}/sessions/{sessionId}", client="Game", fn="GetSession", cred="client",
   doc="Reads one session; 403 unless the caller plays in it, 404 when there is no such session.",
   path_docs={"sessionId": ("SessionId", "The session's id.")},
   returns="GameSessionDetail")

op("games.getSessionRecovery", "GET", "games/{slug}/sessions/{sessionId}/recovery", client="Game",
   fn="GetSessionRecovery", cred="client",
   doc="Reads what it would take to bring the session back: checkpoint size and freshness, restore limits, transport budgets and retention. Its players and the game's owner may read it.",
   path_docs={"sessionId": ("SessionId", "The session's id.")},
   returns="GameSessionRecovery")

op("games.leaveSession", "POST", "games/{slug}/sessions/{sessionId}/leave", client="Game", fn="LeaveSession", cred="client",
   doc="Gives up the caller's place in a persistent world that is not a room's; the last member leaving ends it. 409 for a match or a room's world, 410 once the game has ended.",
   path_docs={"sessionId": ("SessionId", "The session's id.")})

op("games.createAiSession", "POST", "games/{slug}/sessions/ai", client="Game", fn="CreateAiSession", cred="client",
   doc="Starts a practice session against the platform AI seat, which the game's script plays. 422 when the script rejects it, 429 when the game server is busy, 409 at the concurrent-session limit.",
   returns="GameAiSession")


# ---- Matchmaking --------------------------------------------------------------------------------

model("GameMatchmakingTicket", "A matchmaking ticket. While queued, waitedSeconds and searchEloBand say how far the search has widened.", [
    field("ticketId", GUID, "Ticket id."),
    field("status", STR, "queued, matched, cancelled or expired."),
    field("sessionId", GUID, "The matched session, once matched.", opt=True),
    field("waitedSeconds", INT, "How long the ticket has waited."),
    field("searchEloBand", DOUBLE, "The elo band the search currently spans."),
    field("maxWaitSeconds", INT, "How long the ticket may wait before it expires."),
])

model("GameQueue", "A shape of match the game accepts.", [
    field("key", STR, "The queue's key, as passed to EnqueueMatchmaking."),
    field("teams", INT, "Number of teams."),
    field("teamSize", INT, "Players per team."),
    field("players", INT, "Total players in a match of this shape."),
])

op("games.enqueueMatchmaking", "POST", "games/{slug}/matchmaking", client="Game", fn="EnqueueMatchmaking", cred="client",
   doc="Queues the caller for a match. 409 when already queued or at the concurrent-session limit, 404 for an unknown queue, 400 for an empty subset.",
   params=[q("queue", STR, "One of the game's queue keys; omitted, the game's first."),
           q("queues", STR, "A subset of the game's queue keys to be matched in.", repeat=True)],
   returns="GameMatchmakingTicket")

op("games.getQueues", "GET", "games/{slug}/queues", client="Game", fn="GetQueues", cred="client",
   doc="Lists the shapes of match this game accepts.",
   returns=LIST("GameQueue"))

op("games.getMatchmaking", "GET", "games/{slug}/matchmaking", client="Game", fn="GetMatchmaking", cred="client",
   doc="Reads the caller's latest matchmaking ticket. 404 (empty body) when there is none, or when its matched session is no longer joinable.",
   returns="GameMatchmakingTicket")

op("games.cancelMatchmaking", "DELETE", "games/{slug}/matchmaking", client="Game", fn="CancelMatchmaking", cred="client",
   doc="Cancels the caller's queued tickets for this game; succeeds when there are none.")


# ---- Invites ------------------------------------------------------------------------------------

model("GameInvite", "An invitation to play a game.", [
    field("inviteId", GUID, "Invite id."),
    field("from", "GamePlayer", "Who sent it."),
    field("to", "GamePlayer", "Who it is addressed to."),
    field("status", STR, "Invite status, e.g. pending, accepted or declined."),
    field("createdAt", TIME, "When it was sent."),
    field("sessionId", GUID, "The session it started or joined, once accepted.", opt=True),
    field("notified", BOOL, "On a just-sent invite, whether the invitee was notified on a live connection.", opt=True),
    field("targetSessionId", GUID, "The running session it invites into, if any.", opt=True),
])

model("GameInviteLists", "The caller's invites for one game.", [
    field("incoming", LIST("GameInvite"), "Invites addressed to the caller."),
    field("outgoing", LIST("GameInvite"), "Invites the caller sent."),
])

model("GamePendingInvite", "A pending invite addressed to the caller, from either invite system (session or realtime room).", [
    field("inviteId", GUID, "Invite id."),
    field("kind", STR, "Which invite system it belongs to."),
    field("gameSlug", STR, "The game's slug."),
    field("gameName", STR, "The game's display name."),
    field("roomId", GUID, "The realtime room, for a room invite.", opt=True),
    field("from", "GamePlayer", "Who sent it."),
    field("createdAt", TIME, "When it was sent."),
    field("acceptPath", STR, "API path that accepts it."),
    field("declinePath", STR, "API path that declines it."),
    field("inProgress", BOOL, "Whether accepting joins a game already being played."),
    field("sessionId", GUID, "The running session it invites into, if any.", opt=True),
])

request("GameInviteCreate", "Invites a friend to play.", [
    field("toUserId", GUID, "The friend to invite."),
    field("sessionId", GUID, "A running session the caller plays in to invite them into; unset starts a new one on accept.", opt=True),
])

op("games.createInvite", "POST", "games/{slug}/invites", client="Game", fn="CreateInvite", cred="client",
   doc="Invites a friend to play. 403 unless they are a friend, 409 for a duplicate pending invite or the concurrent-session limit, 410 when the target session has ended.",
   body="GameInviteCreate", returns="GameInvite")

op("games.getInvites", "GET", "games/{slug}/invites", client="Game", fn="GetInvites", cred="client",
   doc="Lists the caller's incoming and outgoing invites for this game.",
   returns="GameInviteLists")

op("games.acceptInvite", "POST", "games/{slug}/invites/{inviteId}/accept", client="Game", fn="AcceptInvite", cred="client",
   doc="Accepts an invite, starting or joining its session. 403 when it is not addressed to the caller, 409 when it is no longer pending or at the concurrent-session limit.",
   path_docs={"inviteId": ("InviteId", "The invite's id.")},
   returns="GameInvite")

op("games.declineInvite", "POST", "games/{slug}/invites/{inviteId}/decline", client="Game", fn="DeclineInvite", cred="client",
   doc="Declines an invite. 403 when it is not addressed to the caller, 409 when it is no longer pending.",
   path_docs={"inviteId": ("InviteId", "The invite's id.")})

op("games.getPendingInvites", "GET", "me/game-invites", client="Games", fn="GetPendingInvites", cred="account",
   doc="Lists every pending invite addressed to the caller across games and invite systems: the poll fallback for the game_invite push.",
   returns=LIST("GamePendingInvite"))


# ---- Replays ------------------------------------------------------------------------------------

model("GameReplaySummary", "One of the caller's finished matches.", [
    field("sessionId", GUID, "Session id."),
    field("players", LIST("GamePlayer"), "The players."),
    field("finishedAt", TIME, "When it finished.", opt=True),
    field("result", JSON, "The game-defined result document.", opt=True),
    field("moveCount", INT, "Moves recorded."),
])

model("GameReplayProvenance", "What a match ran under, stamped when it finished.", [
    field("scriptVersion", INT, "The server script version.", opt=True),
    field("runtime", STR, "The runtime.", opt=True),
    field("tickRateHz", DOUBLE, "The tick rate.", opt=True),
])

model("GameReplay", "A finished match's full replay.", [
    field("sessionId", GUID, "Session id."),
    field("players", LIST("GamePlayer"), "The players."),
    field("finishedAt", TIME, "When it finished.", opt=True),
    field("result", JSON, "The game-defined result document.", opt=True),
    field("state", JSON, "The game-defined session state, including its moves."),
    field("recordedWith", "GameReplayProvenance", "What the match ran under.", opt=True),
    field("startedAt", TIME, "When it started.", opt=True),
])

op("games.getMyReplays", "GET", "games/{slug}/replays/mine", client="Game", fn="GetMyReplays", cred="client",
   doc="Lists the caller's finished matches, newest first. 404 when the game does not record replays.",
   params=[q("limit", INT, "How many to return (1-50, default 10).")],
   returns=LIST("GameReplaySummary"))

op("games.getReplay", "GET", "games/{slug}/replays/{sessionId}", client="Game", fn="GetReplay", cred="client",
   doc="Reads one finished match's replay. 404 when the game does not record replays or there is no such replay, 403 unless the caller played in it.",
   path_docs={"sessionId": ("SessionId", "The session's id.")},
   returns="GameReplay")


# ---- Controls -----------------------------------------------------------------------------------

model("GameControlAction", "One action's bindings, in manifest order.", [
    field("action", STR, "The action's name."),
    field("label", STR, "Display label."),
    field("defaultCodes", LIST(STR), "The manifest's default KeyboardEvent.code values."),
    field("codes", LIST(STR), "The effective codes (the caller's override, else the defaults)."),
])

model("GameControls", "The caller's effective control bindings.", [
    field("actions", LIST("GameControlAction"), "Every declared action."),
])

request("GameControlsUpdate", "Replaces the caller's binding overrides.", [
    field("bindings", MAP(LIST(STR)), "Action name to KeyboardEvent.code values; a subset of the declared actions."),
])

op("games.getControls", "GET", "games/{slug}/controls", client="Game", fn="GetControls", cred="client",
   doc="Reads the caller's effective control bindings. 404 when the game is unknown or declares no controls.",
   returns="GameControls")

op("games.putControls", "PUT", "games/{slug}/controls", client="Game", fn="PutControls", cred="client",
   doc="Replaces the caller's binding overrides and returns the new effective bindings. 400 for an unknown action or invalid code.",
   body="GameControlsUpdate", returns="GameControls")

op("games.deleteControls", "DELETE", "games/{slug}/controls", client="Game", fn="DeleteControls", cred="client",
   doc="Removes the caller's overrides, returning every action to its default bindings.")


# ---- Settings -----------------------------------------------------------------------------------

model("GamePlayerSetting", "One stored setting.", [
    field("key", STR, "The setting's name."),
    field("value", JSON, "The game-defined value (may be null)."),
    field("updatedAt", TIME, "When it was last written."),
])

model("GamePlayerSettingsLimits", "The size rules in force for this game's settings.", [
    field("maxKeys", INT, "Most settings one player may keep for this game."),
    field("maxKeyLength", INT, "Longest setting name."),
    field("maxTotalBytes", INT64, "Byte allowance for one player in this game."),
    field("maxAccountBytes", INT64, "The account's allowance across every game's settings."),
])

model("GamePlayerSettings", "The caller's whole settings map for one game, with its cost against the budget.", [
    field("slug", STR, "The game's slug."),
    field("settings", MAP(JSON), "Setting name to game-defined value."),
    field("count", INT, "Number of settings stored."),
    field("bytes", INT64, "Bytes they use."),
    field("updatedAt", TIME, "When any setting last changed.", opt=True),
    field("limits", "GamePlayerSettingsLimits", "The limits in force."),
])

request("GameSettingsUpdate", "A settings map to store or merge.", [
    field("settings", MAP(JSON), "Setting name to game-defined value; when merging, a null value removes its key."),
])

request("GameSettingValue", "One setting's value.", [
    field("value", JSON, "The game-defined value; an explicit null is stored as a value."),
])

op("games.getSettings", "GET", "games/{slug}/settings", client="Game", fn="GetSettings", cred="client",
   doc="Reads every setting the caller stored for this game, with the size limits.",
   returns="GamePlayerSettings")

op("games.putSettings", "PUT", "games/{slug}/settings", client="Game", fn="PutSettings", cred="client",
   doc="Replaces the caller's whole settings map; keys the body omits are removed. 413 past a size limit.",
   body="GameSettingsUpdate", returns="GamePlayerSettings")

op("games.patchSettings", "PATCH", "games/{slug}/settings", client="Game", fn="PatchSettings", cred="client",
   doc="Merges into the stored map (RFC 7396): unmentioned keys stay, a null value removes its key. 413 past a size limit.",
   body="GameSettingsUpdate", returns="GamePlayerSettings")

op("games.deleteSettings", "DELETE", "games/{slug}/settings", client="Game", fn="DeleteSettings", cred="client",
   doc="Clears every setting the caller stored for this game.")

op("games.getSetting", "GET", "games/{slug}/settings/{key}", client="Game", fn="GetSetting", cred="client",
   doc="Reads one setting; 404 when it is not stored.",
   path_docs={"key": ("Key", "The setting's name.")},
   returns="GamePlayerSetting")

op("games.putSetting", "PUT", "games/{slug}/settings/{key}", client="Game", fn="PutSetting", cred="client",
   doc="Stores one setting. 400 for an invalid key, 413 past a size limit.",
   path_docs={"key": ("Key", "The setting's name.")},
   body="GameSettingValue", returns="GamePlayerSetting")

op("games.deleteSetting", "DELETE", "games/{slug}/settings/{key}", client="Game", fn="DeleteSetting", cred="client",
   doc="Removes one setting.",
   path_docs={"key": ("Key", "The setting's name.")})


# ---- Dedicated server -------------------------------------------------------------------------

op("gameServer.getSession", "GET", "games/{slug}/server/sessions/{sessionId}", client="GameServer", fn="GetSession", cred="server",
   doc="Reads one of this game's sessions with the server token, for reconciling after a restore. 403 for any other credential.",
   path_docs={"sessionId": ("SessionId", "The session's id.")},
   returns="GameSessionDetail")


# ---- Owner diagnostics --------------------------------------------------------------------------

model("GameSessionDiagnostics", "Session counts.", [
    field("active", INT, "Active sessions."),
    field("finished", INT, "Finished sessions."),
    field("liveConnections", INT, "Open game-socket connections."),
    field("withLiveConnection", INT, "Active sessions with at least one live connection."),
    field("oldestActiveSince", TIME, "When the oldest active session started.", opt=True),
])

model("GameScriptDiagnostics", "Script metering against its budgets.", [
    field("invocations", INT64, "Script invocations."),
    field("averageMillis", DOUBLE, "Average invocation time."),
    field("peakMillis", INT, "Slowest invocation."),
    field("lastInvokedAt", TIME, "When the script last ran.", opt=True),
    field("cpuMillisBudget", INT, "CPU budget per invocation."),
    field("memoryBudgetBytes", INT64, "Memory budget."),
    field("maxStatements", INT64, "Statement budget per invocation."),
])

model("GameMatchmakingDiagnostics", "The matchmaking queue.", [
    field("queued", INT, "Tickets queued."),
    field("waitingLongestSeconds", INT, "How long the oldest ticket has waited."),
    field("widestSearchBand", DOUBLE, "The widest current elo search band."),
    field("maxWaitSeconds", INT, "How long a ticket may wait."),
])

model("GameWebhookDiagnostics", "Webhook health.", [
    field("endpoints", INT, "Registered endpoints."),
    field("disabledEndpoints", INT, "Endpoints disabled by the breaker."),
    field("pending", INT, "Deliveries waiting."),
    field("dead", INT, "Deliveries that gave up."),
])

model("GameWriteBufferDiagnostics", "This server process's unflushed game state.", [
    field("enabled", BOOL, "Whether write buffering is on."),
    field("pendingSessions", INT, "Sessions with unflushed state."),
    field("pendingBytes", INT64, "Unflushed bytes."),
    field("maxPendingBytes", INT64, "The buffer's limit."),
])

model("GameDiagnostics", "What a game's owner can see about the game while it runs.", [
    field("slug", STR, "The game's slug."),
    field("runtime", STR, "The game's runtime."),
    field("enabled", BOOL, "Whether the game is enabled."),
    field("tickRateHz", DOUBLE, "The game's tick rate."),
    field("sessions", "GameSessionDiagnostics", "Sessions and live connections."),
    field("script", "GameScriptDiagnostics", "Script metering."),
    field("matchmaking", "GameMatchmakingDiagnostics", "The matchmaking queue."),
    field("webhooks", "GameWebhookDiagnostics", "Webhook health."),
    field("writeBuffer", "GameWriteBufferDiagnostics", "Unflushed state."),
    field("observedAt", TIME, "When the snapshot was taken."),
])

op("games.getDiagnostics", "GET", "games/{slug}/diagnostics", client="Game", fn="GetDiagnostics", cred="account",
   doc="Reads the owner's live snapshot of the game: sessions, script metering, matchmaking, webhook health and unflushed state. Owner only.",
   returns="GameDiagnostics")


# ---- Owner webhooks -----------------------------------------------------------------------------

model("GameWebhookEndpoint", "A webhook endpoint the game's owner registered.", [
    field("id", GUID, "Endpoint id."),
    field("url", STR, "The https callback URL."),
    field("events", LIST(STR), "The event types it receives."),
    field("enabled", BOOL, "False once the breaker has disabled it."),
    field("consecutiveFailures", INT, "Failed deliveries in a row."),
    field("disabledReason", STR, "Why it was disabled.", opt=True),
    field("createdAt", TIME, "When it was registered."),
    field("secret", STR, "The signing secret; returned only by CreateWebhook.", opt=True),
])

request("GameWebhookCreate", "Registers a webhook endpoint.", [
    field("url", STR, "The https callback URL; must not resolve into a private network."),
    field("events", LIST(STR), "Event types to receive; unset subscribes to every event type.", opt=True),
])

op("games.getWebhooks", "GET", "games/{slug}/webhooks", client="Game", fn="GetWebhooks", cred="account",
   doc="Lists the game's webhook endpoints (without secrets). Owner only (403).",
   returns=LIST("GameWebhookEndpoint"))

op("games.createWebhook", "POST", "games/{slug}/webhooks", client="Game", fn="CreateWebhook", cred="account",
   doc="Registers a webhook endpoint; the response carries its signing secret, once. 400 for an invalid URL or event, 409 past five endpoints, 403 unless the owner.",
   body="GameWebhookCreate", returns="GameWebhookEndpoint")

op("games.deleteWebhook", "DELETE", "games/{slug}/webhooks/{endpointId}", client="Game", fn="DeleteWebhook", cred="account",
   doc="Removes a webhook endpoint; 404 when there is no such endpoint.",
   path_docs={"endpointId": ("EndpointId", "The endpoint's id.")})

op("games.resumeWebhook", "POST", "games/{slug}/webhooks/{endpointId}/resume", client="Game", fn="ResumeWebhook", cred="account",
   doc="Clears the breaker on a disabled endpoint after fixing it.",
   path_docs={"endpointId": ("EndpointId", "The endpoint's id.")},
   returns="GameWebhookEndpoint")


# ---- External links -----------------------------------------------------------------------------

model("GameLinkCheck", "Whether a link the game declares may be opened now.", [
    field("id", STR, "The link's id in the game's manifest."),
    field("url", STR, "The declared URL."),
    field("status", STR, "approved when it may be opened; otherwise pending, rejected or revoked."),
])

op("games.checkLink", "GET", "games/{slug}/links/{id}", client="Game", fn="CheckLink", cred="client",
   doc="Checks a declared external link just before opening it; open it only when approved. 404 link_unknown when the game declares no such link.",
   path_docs={"id": ("LinkId", "The link's id in the game's manifest.")},
   returns="GameLinkCheck")
