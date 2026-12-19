"""Platform-hosted browser games and their owner tools (GitHubGamesController,
GitHubGameRemoteObjectsController; spec/hosting.html, spec/game-remote-objects.html).

/me/github-games/... is the caller's own games (404 for a game the caller does not own);
/github-games/... is the browse list and its art. Uploads (bundles, folders, remote objects) send
the raw bytes as the body; a multi-part remote-object upload is a sequence of PutRemoteObject calls
with a Content-Range header each."""
from dsl import *

GAME = {"id": ("GameId", "The game's id (its uid).")}
OFFER = {"offerId": ("OfferId", "The transfer offer's id.")}

# ---------------------------------------------------------------------------------------------
# Games
# ---------------------------------------------------------------------------------------------

model("BrowserGameHosting", "Platform hosting and deployment state of a game.", [
    field("hostingEnabled", BOOL, "Whether the platform hosts the game's files (\"Deploy to starhermit\")."),
    field("hostedUrl", STR, "The game's launch URL on its <uid>.starhermit.com origin.", opt=True),
    field("deployStatus", STR, "none, pending, live or failed."),
    field("pinnedCommitSha", STR, "The commit (sha or branch) the owner pinned.", opt=True),
    field("deployedCommitSha", STR, "The commit currently served.", opt=True),
    field("deployError", STR, "Why the last deploy failed.", opt=True),
    field("deployedAt", TIME, "When the served files were last published.", opt=True),
    field("externalLaunchUrl", STR, "Set only for a hosted-URL game whose mirror failed because the source is not a static site: open it in a browser instead.", opt=True),
    field("engineVersion", STR, "The StarHermit engine release the deployed manifest pins.", opt=True),
    field("deployWarning", STR, "A non-fatal deploy warning, e.g. an unknown or revoked engine release.", opt=True),
])

model("BrowserGameLink", "A link a game's manifest puts on its details page (link.<label>=https://...).", [
    field("label", STR, "The link's label."),
    field("url", STR, "The https URL."),
])

_GAME_FIELDS_HEAD = [
    field("id", GUID, "The game's id (its uid)."),
    field("repoUrl", STR, "The submitted URL (repository or hosted page); empty for an uploaded game."),
    field("ownerLogin", STR, "The repository owner's GitHub login; empty when there is no repository."),
    field("repoName", STR, "The repository name; empty when there is no repository."),
    field("displayName", STR, "The game's name."),
    field("launchPath", STR, "The page to open, relative to the game's root."),
    field("serverScriptPath", STR, "The declared server script, when the game has a scripted backend.", opt=True),
    field("gameSlug", STR, "The slug its /games/{slug} API is addressed by; unset for an unverified repository submission.", opt=True),
    field("isVerifiedOwner", BOOL, "Whether the submitter is the proven owner of the source."),
    field("metadataSource", STR, "Where the name and launch path came from (e.g. starhermit.txt or manual)."),
    field("createdAt", TIME, "When the game was added."),
    field("coverArtSource", STR, "upload or manifest when the game has cover art (fetch GetCoverArt), else unset.", opt=True),
    field("coverArtUpdatedAt", TIME, "When the cover last changed, for cache-busting.", opt=True),
]
_GAME_FIELDS_TAIL = [
    field("hosting", "BrowserGameHosting", "Platform hosting state."),
    field("description", STR, "The manifest's description.", opt=True),
    field("releaseNotesUpdatedAt", TIME, "When the release notes last changed; fetch them with GetReleaseNotes.", opt=True),
    field("serverRuntime", STR, "The backend runtime (script or container), when the game has one.", opt=True),
    field("bannerArtSource", STR, "manifest when the game declares a banner (fetch GetBannerArt), else unset.", opt=True),
    field("bannerArtUpdatedAt", TIME, "When the banner last changed.", opt=True),
    field("tags", LIST(STR), "The manifest's tags."),
    field("links", LIST("BrowserGameLink"), "The manifest's details-page links."),
    field("isDisabled", BOOL, "Whether the owner has disabled the game (hidden from everyone else)."),
]

model("BrowserGame", "One of the caller's shared games.", _GAME_FIELDS_HEAD + _GAME_FIELDS_TAIL)

model("SharedBrowserGame", "A game on the browse list: a submission plus who shared it.", _GAME_FIELDS_HEAD + [
    field("submittedByUserId", GUID, "The sharing account."),
    field("submittedByUsername", STR, "The sharing account's name."),
] + _GAME_FIELDS_TAIL)

model("RemovedBrowserGame", "One of the caller's removed games.", [
    field("id", GUID, "The game's id."),
    field("displayName", STR, "The game's name."),
    field("repoUrl", STR, "Its submitted URL; empty for an uploaded game."),
    field("removedAt", TIME, "When it was removed.", opt=True),
    field("restorable", BOOL, "Whether Restore applies (an uploaded game); others come back by submitting their URL again."),
    field("filesKept", BOOL, "Whether the parked files still exist, i.e. whether a restore is live at once."),
])

model("BrowserGameReleaseNotes", "A game's release notes from its starhermit.txt.", [
    field("id", GUID, "The game's id."),
    field("releaseNotes", STR, "The notes.", opt=True),
    field("updatedAt", TIME, "When they last changed.", opt=True),
    field("commitSha", STR, "The commit they were read from.", opt=True),
])

model("BrowserGameGitHubLink", "Whether the caller has linked a GitHub identity.", [
    field("linked", BOOL, "Whether a GitHub identity is linked."),
    field("login", STR, "Its GitHub login.", opt=True),
])

request("SubmitBrowserGameRequest", "Share a game by URL.", [
    field("repoUrl", STR, "A github.com repository URL or a hosted page URL."),
    field("displayName", STR, "Name for a game without a starhermit.txt.", opt=True),
    field("launchPath", STR, "Page to open for a game without a starhermit.txt.", opt=True),
])

request("ChangeBrowserGameUrlRequest", "Point a game at a different URL.", [
    field("repoUrl", STR, "The destination URL."),
    field("displayName", STR, "Read only for a hosted-URL destination, which has no manifest to name the game.", opt=True),
])

request("SetBrowserGameCoverArtRequest", "Cover art upload.", [
    field("imageBase64", STR, "The image, base64 (PNG, JPEG, GIF, WEBP, BMP or SVG; at most 4 MB decoded)."),
])

request("SetBrowserGameDisabledRequest", "Disable or re-enable a game.", [
    field("disabled", BOOL, "true to disable, false to enable."),
])

request("SetBrowserGameHostingRequest", "Turn platform hosting on or off.", [
    field("enabled", BOOL, "Whether the platform should host the game."),
])

request("SetBrowserGameDeploymentRequest", "Pin the commit to serve.", [
    field("commit", STR, "A commit sha or branch; unset to follow the default branch.", opt=True),
])

model("BrowserGameOwnerPass", "A one-time link that opens the game on its own origin with the owner's pass.", [
    field("url", STR, "Navigate to this at once: it sets the owner-pass cookie (12 hours) on the game's origin and redirects to the launch path."),
    field("expiresAt", TIME, "When the link stops working (two minutes after issue)."),
    field("launchUrl", STR, "The game's plain launch URL."),
])

model("BrowserGameBundleResult", "What a bundle push changed.", [
    field("clientPublished", BOOL, "Whether client files were published."),
    field("serverImageLoaded", BOOL, "Whether a server image was loaded."),
    field("imageDigest", STR, "The loaded image's digest.", opt=True),
    field("bytesReceived", INT64, "Bytes read off the request."),
    field("mode", STR, "replace or merge."),
    field("filesRemoved", INT, "Files a merge's remove.txt deleted."),
    field("engineVersion", STR, "The engine release the deployed manifest pins.", opt=True),
    field("deployWarning", STR, "A non-fatal warning, e.g. an unknown engine release.", opt=True),
    field("staged", BOOL, "Whether the update is held back until its WebAssembly is compiled; the live game is unchanged until then."),
    field("promoteBy", TIME, "When a held update goes live at the latest.", opt=True),
    field("aotBuildsWaiting", INT, "Builds a held update is waiting for.", opt=True),
])

model("BrowserGameFolderUpload", "A game created from an uploaded folder.", [
    field("game", "BrowserGame", "The new game.", opt=True),
    field("bytesReceived", INT64, "Bytes read off the request."),
])

model("BrowserGameAudience", "Aggregate audience figures for one game.", [
    field("totalPlayers", INT, "Distinct players ever."),
    field("playingNow", INT, "Distinct players with a session open inside the liveness window."),
    field("totalSessions", INT64, "Sessions ever."),
    field("totalPlaytimeMinutes", INT64, "Total playtime in minutes."),
    field("lastPlayedAt", TIME, "When anyone last played.", opt=True),
    field("livenessWindowHours", INT, "How recent an open session must be to count as playing now."),
])

model("BrowserGameSessionPlayer", "A participant in one of the game's sessions.", [
    field("userId", GUID, "The player's account id."),
    field("username", STR, "The player's name."),
])

model("BrowserGameSession", "One live session of the owner's game.", [
    field("sessionId", GUID, "The session id."),
    field("status", STR, "The session status."),
    field("players", LIST("BrowserGameSessionPlayer"), "Its participants."),
    field("createdAt", TIME, "When it started."),
    field("finishedAt", TIME, "When it finished.", opt=True),
    field("myTurn", BOOL, "Whether it is the caller's turn, in a turn-based game.", opt=True),
    field("deadline", INT64, "The current turn deadline, Unix milliseconds.", opt=True),
    field("pausedAt", TIME, "Set while a persistent session sits paused with nobody in it.", opt=True),
])

# ---------------------------------------------------------------------------------------------
# Transfers
# ---------------------------------------------------------------------------------------------

request("TransferBrowserGameRequest", "Offer a game to another account.", [
    field("toUserId", GUID, "The recipient account."),
])

model("BrowserGameTransfer", "A pending (or just-resolved) offer to hand a game to another account.", [
    field("id", GUID, "The offer id."),
    field("gameId", GUID, "The game offered."),
    field("gameTitle", STR, "The game's name."),
    field("fromUserId", GUID, "The offering owner."),
    field("fromUsername", STR, "The offering owner's name."),
    field("toUserId", GUID, "The recipient."),
    field("toUsername", STR, "The recipient's name."),
    field("status", STR, "pending, accepted, declined, cancelled or superseded."),
    field("createdAt", TIME, "When the offer was made."),
])

# ---------------------------------------------------------------------------------------------
# Owner leaderboards, achievements and ratings
# ---------------------------------------------------------------------------------------------

model("BrowserGameAchievement", "An achievement of the owner's game, declared or owner-created.", [
    field("id", GUID, "The achievement id."),
    field("key", STR, "The key the game's server unlocks it by."),
    field("name", STR, "Display name."),
    field("description", STR, "Description."),
    field("icon", STR, "Icon URL.", opt=True),
    field("secret", BOOL, "Hidden until unlocked."),
    field("points", INT, "Points it is worth."),
    field("origin", STR, "declared (from the game's script or container) or owner."),
    field("unlocks", INT, "How many players have unlocked it."),
    field("createdAt", TIME, "When it was created."),
    field("updatedAt", TIME, "When it last changed."),
])

request("CreateBrowserGameAchievementRequest", "A new owner-created achievement.", [
    field("key", STR, "The key the game's server unlocks it by; unique in the game."),
    field("name", STR, "Display name."),
    field("description", STR, "Description."),
    field("icon", STR, "Icon URL.", opt=True),
    field("secret", BOOL, "Hidden until unlocked.", opt=True),
    field("points", INT, "Points it is worth.", opt=True),
])

request("UpdateBrowserGameAchievementRequest", "Changes to an owner-created achievement; unset fields are left alone.", [
    field("name", STR, "Display name.", opt=True),
    field("description", STR, "Description.", opt=True),
    field("icon", STR, "Icon URL.", opt=True),
    field("secret", BOOL, "Hidden until unlocked.", opt=True),
    field("points", INT, "Points it is worth.", opt=True),
])

model("BrowserGameLeaderboard", "A leaderboard of the owner's game.", [
    field("id", GUID, "The leaderboard id."),
    field("softwareTitleId", GUID, "Unset for a game's board.", opt=True),
    field("gameDefinitionId", GUID, "The game definition that owns it.", opt=True),
    field("key", STR, "The key the game's server submits scores under.", opt=True),
    field("name", STR, "Display name."),
    field("scoreType", STR, "The score type (e.g. integer)."),
    field("sortDirection", STR, "asc or desc."),
    field("resetSchedule", STR, "How often it starts over; unset for never.", opt=True),
    field("currentPeriodStartedAt", TIME, "When the current period began.", opt=True),
    field("nextResetAt", TIME, "When it next starts over.", opt=True),
    field("minScore", DOUBLE, "Lowest accepted score.", opt=True),
    field("maxScore", DOUBLE, "Highest accepted score.", opt=True),
    field("scope", STR, "The board's scope."),
    field("region", STR, "The board's region.", opt=True),
    field("isActive", BOOL, "Whether it accepts scores."),
    field("createdAt", TIME, "When it was created."),
    field("updatedAt", TIME, "When it last changed."),
])

request("CreateBrowserGameLeaderboardRequest", "A new leaderboard for the owner's game.", [
    field("key", STR, "The key the game's server submits scores under; unique in the game."),
    field("name", STR, "Display name."),
    field("scoreType", STR, "Score type; integer when unset.", opt=True),
    field("sortDirection", STR, "asc or desc; desc when unset.", opt=True),
    field("minScore", DOUBLE, "Lowest accepted score.", opt=True),
    field("maxScore", DOUBLE, "Highest accepted score.", opt=True),
    field("isActive", BOOL, "Whether it accepts scores.", opt=True),
    field("resetSchedule", STR, "How often it starts over; unset for never.", opt=True),
])

request("UpdateBrowserGameLeaderboardRequest", "Changes to a leaderboard; unset fields are left alone.", [
    field("name", STR, "Display name.", opt=True),
    field("minScore", DOUBLE, "Lowest accepted score.", opt=True),
    field("maxScore", DOUBLE, "Highest accepted score.", opt=True),
    field("isActive", BOOL, "Whether it accepts scores.", opt=True),
    field("resetSchedule", STR, "How often it starts over; send never to stop resetting.", opt=True),
])

model("BrowserGameEloReset", "A player's rating after an owner reset it.", [
    field("userId", GUID, "The player."),
    field("elo", DOUBLE, "Their rating now (the starting rating)."),
])

# ---------------------------------------------------------------------------------------------
# Limits and remote objects
# ---------------------------------------------------------------------------------------------

model("BrowserGameAccountUsage", "An account-wide allowance and its usage.", [
    field("maxBytes", INT64, "The account's allowance in bytes."),
    field("usedBytes", INT64, "Bytes the account uses."),
])

model("BrowserGameRemoteLimits", "A game's remote-object limits and usage.", [
    field("maxBytes", INT64, "Remote-object bytes the game may hold."),
    field("maxObjects", INT64, "Remote objects the game may hold."),
    field("usedBytes", INT64, "Remote-object bytes the game holds."),
    field("usedObjects", INT64, "Remote objects the game holds."),
    field("account", "BrowserGameAccountUsage", "The owner's account-wide remote-object allowance."),
    field("retentionDays", INT, "How long an object no deployed version lists stays served."),
    field("maxObjectBytes", INT64, "Largest single object."),
    field("maxPartBytes", INT64, "Largest part of a Content-Range upload."),
    field("baseUrl", STR, "Where the game's origin serves its objects (https://<uid>.starhermit.com/_remote/)."),
])

model("BrowserGameLimits", "A game's upload limits and usage, what a publish checks before sending anything.", [
    field("maxBytes", INT64, "The game's own allowance for one push (a repository game's deploy cap), before the account's hosting allowance caps it."),
    field("maxPaths", INT, "Files and directories the game may hold, not counting client/ and the root manifest."),
    field("usedBytes", INT64, "Bytes the game's hosted files use."),
    field("raised", BOOL, "Whether an operator set a per-game value for these limits."),
    field("account", "BrowserGameAccountUsage", "The owner's hosting allowance and usage."),
    field("remote", "BrowserGameRemoteLimits", "Remote-object limits and usage."),
])

model("BrowserGameMissingRemoteObject", "A remote object the game has not uploaded.", [
    field("sha256", STR, "The object's SHA-256 (of the inflated file), hex."),
    field("compressed", BOOL, "Whether it is a zlib stream (uploaded as <sha256>.z)."),
    field("size", INT64, "The file's size, inflated (send as X-Remote-File-Size for a .z object)."),
    field("stored", INT64, "Bytes to upload."),
    field("name", STR, "The name to PUT: <sha256> or <sha256>.z."),
    field("object", STR, "Its path below the remote base URL (<ab>/<name>).", name="ObjectPath"),
])

model("BrowserGameBlockedRemoteObject", "A remote object a takedown names; it will never be accepted.", [
    field("sha256", STR, "The object's SHA-256, hex."),
    field("reason", STR, "Why it was taken down."),
])

model("BrowserGameRemoteObjectsMissing", "Which objects of a package's remote index the game still needs to upload.", [
    field("listed", INT, "Objects the index lists."),
    field("missing", LIST("BrowserGameMissingRemoteObject"), "Objects to upload."),
    field("missingBytes", INT64, "Bytes the missing objects take."),
    field("blocked", LIST("BrowserGameBlockedRemoteObject"), "Objects a takedown names."),
    field("fits", BOOL, "Whether the missing objects fit the game's and account's limits."),
    field("remote", "BrowserGameRemoteLimits", "The limits they must fit."),
])

model("BrowserGameRemoteObjectUpload", "The result of uploading a remote object or one part of it.", [
    field("complete", BOOL, "Whether the object is now stored and verified."),
    field("receivedBytes", INT64, "Bytes received so far; the next part starts here."),
    field("alreadyHeld", BOOL, "Whether the game already held the object (nothing was stored)."),
])

model("BrowserGameRemoteObjectPrune", "What a prune released.", [
    field("released", INT, "Objects released."),
    field("releasedBytes", INT64, "Bytes released."),
    field("remote", "BrowserGameRemoteLimits", "Limits and usage afterwards."),
])

# ---------------------------------------------------------------------------------------------
# Operations: browse list and art
# ---------------------------------------------------------------------------------------------

C = "BrowserGames"

op("browserGames.listAll", "GET", "github-games", client=C, fn="ListAll", cred="optional",
   doc="Browses everyone's shared games (disabled games only for their owner). Readable signed out.",
   returns=LIST("SharedBrowserGame"))

op("browserGames.getReleaseNotes", "GET", "github-games/{id}/release-notes", client=C, fn="GetReleaseNotes", cred="optional",
   doc="Reads a shared game's release notes from its starhermit.txt; Readable signed out; 404 for a game the caller cannot see.",
   path_docs=GAME, returns="BrowserGameReleaseNotes")

op("browserGames.getIcon", "GET", "github-games/{id}/icon", client=C, fn="GetIcon", cred="none",
   doc="Downloads the game's icon (its page's favicon, else the repo owner's avatar, else the platform default). Anonymous; 404 only for a game that does not exist.",
   path_docs=GAME, returns=BYTES)

op("browserGames.getCoverArt", "GET", "github-games/{id}/cover", client=C, fn="GetCoverArt", cred="none",
   doc="Downloads the game's cover art, else its icon; the X-Starhermit-Art header says which was served. Anonymous.",
   path_docs=GAME, returns=BYTES)

op("browserGames.getBannerArt", "GET", "github-games/{id}/banner", client=C, fn="GetBannerArt", cred="none",
   doc="Downloads the details-page banner, else what GetCoverArt serves; X-Starhermit-Art is banner, cover, icon or default. Anonymous.",
   path_docs=GAME, returns=BYTES)

op("browserGames.setCoverArt", "PUT", "me/github-games/{id}/cover", client=C, fn="SetCoverArt",
   doc="Owner: uploads cover art, which overrides the manifest's cover=. 400 for data that is not a PNG, JPEG, GIF, WEBP, BMP or SVG image of at most 4 MB.",
   path_docs=GAME, body="SetBrowserGameCoverArtRequest", returns=NOCONTENT)

op("browserGames.clearCoverArt", "DELETE", "me/github-games/{id}/cover", client=C, fn="ClearCoverArt",
   doc="Owner: drops the uploaded cover; the game falls back to its manifest's cover=, then its icon.",
   path_docs=GAME, returns=NOCONTENT)

op("browserGames.getGitHubLink", "GET", "me/github", client=C, fn="GetGitHubLink",
   doc="Whether the caller has linked a GitHub identity, and its login.",
   returns="BrowserGameGitHubLink")

# ---------------------------------------------------------------------------------------------
# Operations: the caller's games
# ---------------------------------------------------------------------------------------------

op("browserGames.listMine", "GET", "me/github-games", client=C, fn="ListMine",
   doc="Lists the caller's shared games.", returns=LIST("BrowserGame"))

op("browserGames.submit", "POST", "me/github-games", client=C, fn="Submit",
   doc="Shares a game by URL (201). 409 for a duplicate or a server provisioning conflict; 403 when the repo declares a backend and the caller has not proved they own it; 429 when rate limited.",
   body="SubmitBrowserGameRequest", returns="BrowserGame")

op("browserGames.claim", "POST", "me/github-games/{id}/claim", client=C, fn="Claim",
   doc="Takes ownership of a game someone else shared; the caller's linked GitHub account must own the repository, which must carry a valid starhermit.txt. 403 when not the repo owner, 409 when already the owner or the account has no room.",
   path_docs=GAME, returns="BrowserGame")

op("browserGames.changeUrl", "PUT", "me/github-games/{id}/url", client=C, fn="ChangeUrl",
   doc="Re-points the game at a different URL, keeping its id, origin and history, and redeploys. 403 when the caller cannot prove the destination is theirs or its manifest names another owner; 409 for a duplicate or unchanged URL.",
   path_docs=GAME, body="ChangeBrowserGameUrlRequest", returns="BrowserGame")

op("browserGames.delete", "DELETE", "me/github-games/{id}", client=C, fn="Delete",
   doc="Removes one of the caller's games; an uploaded game's files are parked so it can be restored.",
   path_docs=GAME, returns=NOCONTENT)

op("browserGames.listRemoved", "GET", "me/github-games/removed", client=C, fn="ListRemoved",
   doc="Lists the caller's removed games, so a client can offer to restore an uploaded one.",
   returns=LIST("RemovedBrowserGame"))

op("browserGames.restore", "POST", "me/github-games/{id}/restore", client=C, fn="Restore",
   doc="Restores a removed uploaded game with its id, origin and history. 409 for a game with a source (submit its URL again) or when the account has no room.",
   path_docs=GAME, returns="BrowserGame")

op("browserGames.setDisabled", "PUT", "me/github-games/{id}/disabled", client=C, fn="SetDisabled",
   doc="Owner: disables or re-enables the game. A disabled game answers everyone but its owner as missing, its origin included (the owner reaches it through CreateOwnerPass); repeating the current state is harmless.",
   path_docs=GAME, body="SetBrowserGameDisabledRequest", returns="BrowserGame")

op("browserGames.createOwnerPass", "POST", "me/github-games/{id}/owner-pass", client=C, fn="CreateOwnerPass",
   doc="Owner: a two-minute link that opens the game on its own origin with the owner's pass, which a disabled game's origin requires. 404 when the game is not the caller's or has no hosted origin.",
   path_docs=GAME, returns="BrowserGameOwnerPass")

op("browserGames.setHosting", "PUT", "me/github-games/{id}/hosting", client=C, fn="SetHosting",
   doc="Owner: turns platform hosting on or off. 429 when rate limited.",
   path_docs=GAME, body="SetBrowserGameHostingRequest", returns="BrowserGameHosting")

op("browserGames.getDeployment", "GET", "me/github-games/{id}/deployment", client=C, fn="GetDeployment",
   doc="Owner: the current hosting and deployment state.",
   path_docs=GAME, returns="BrowserGameHosting")

op("browserGames.setDeployment", "PUT", "me/github-games/{id}/deployment", client=C, fn="SetDeployment",
   doc="Owner: pins the commit (sha or branch) to serve and queues a redeploy; 400 for an uploaded game, which has no repository to point at.",
   path_docs=GAME, body="SetBrowserGameDeploymentRequest", returns="BrowserGameHosting")

op("browserGames.uploadBundle", "POST", "me/github-games/{id}/bundle", client=C, fn="UploadBundle",
   doc="Owner: pushes the game's files as one .tar.gz (Content-Type application/gzip): client/ files, optionally a server image. An update held for its ahead-of-time builds comes back staged (202). 413 with limitBytes, maxBytes and maxPaths when over the game's or account's allowance.",
   path_docs=GAME, body=BYTES, body_doc="The .tar.gz archive.",
   params=[q("mode", STR, "replace (default: the archive is the whole game) or merge (add/overwrite, delete what remove.txt lists).")],
   returns="BrowserGameBundleResult")

op("browserGames.createFromFolder", "POST", "me/github-games/upload", client=C, fn="CreateFromFolder",
   doc="Adds a game from a local folder sent as one .tar.gz (client/ plus an optional starhermit.txt), answering 201. 413 with limitBytes and maxPaths when over the allowance.",
   body=BYTES, body_doc="The .tar.gz archive.",
   params=[q("displayName", STR, "The game's name, unless starhermit.txt has name=."),
           q("launchPath", STR, "The page to open, unless starhermit.txt has launch=.")],
   returns="BrowserGameFolderUpload")

op("browserGames.getStats", "GET", "me/github-games/{id}/stats", client=C, fn="GetStats",
   doc="Owner: how many people have played the game and how many are playing now (aggregates only).",
   path_docs=GAME, returns="BrowserGameAudience")

op("browserGames.getSessions", "GET", "me/github-games/{id}/sessions", client=C, fn="GetSessions",
   doc="Owner: the live sessions of the game's server. 404 for a game without a slug.",
   path_docs=GAME, returns=LIST("BrowserGameSession"))

op("browserGames.endSession", "DELETE", "me/github-games/{id}/sessions/{sessionId}", client=C, fn="EndSession",
   doc="Owner: ends one live session as abandoned (no winner, no elo), returning its capacity seat.",
   path_docs={**GAME, "sessionId": ("SessionId", "The session to end.")}, returns=NOCONTENT)

# ---------------------------------------------------------------------------------------------
# Operations: transfers
# ---------------------------------------------------------------------------------------------

op("browserGames.transfer", "POST", "me/github-games/{id}/transfer", client=C, fn="Transfer",
   doc="Offers the game to another account; nothing moves until the recipient accepts. Returns the pending offer, superseding any earlier one.",
   path_docs=GAME, body="TransferBrowserGameRequest", returns="BrowserGameTransfer")

op("browserGames.getIncomingTransfers", "GET", "me/github-games/transfers/incoming", client=C, fn="GetIncomingTransfers",
   doc="Transfer offers awaiting the caller's decision.", returns=LIST("BrowserGameTransfer"))

op("browserGames.getOutgoingTransfers", "GET", "me/github-games/transfers/outgoing", client=C, fn="GetOutgoingTransfers",
   doc="Pending transfer offers the caller made and may still cancel.", returns=LIST("BrowserGameTransfer"))

op("browserGames.acceptTransfer", "POST", "me/github-games/transfers/{offerId}/accept", client=C, fn="AcceptTransfer",
   doc="Accepts an offer made to the caller; the game becomes theirs now. 409 when the caller's game or hosting allowance cannot take it, or the game moved or was removed since the offer.",
   path_docs=OFFER, returns="BrowserGame")

op("browserGames.declineTransfer", "POST", "me/github-games/transfers/{offerId}/decline", client=C, fn="DeclineTransfer",
   doc="Declines an offer made to the caller; nothing moves.",
   path_docs=OFFER, returns="BrowserGameTransfer")

op("browserGames.cancelTransfer", "POST", "me/github-games/transfers/{offerId}/cancel", client=C, fn="CancelTransfer",
   doc="Withdraws a pending offer the caller made.",
   path_docs=OFFER, returns="BrowserGameTransfer")

# ---------------------------------------------------------------------------------------------
# Operations: owner achievements, leaderboards, ratings (409 for a game without a server backend)
# ---------------------------------------------------------------------------------------------

ACH = {**GAME, "achievementId": ("AchievementId", "The achievement's id.")}
LB = {**GAME, "leaderboardId": ("LeaderboardId", "The leaderboard's id.")}

op("browserGames.getAchievements", "GET", "me/github-games/{id}/achievements", client=C, fn="GetAchievements",
   doc="Owner: every achievement of the game, declared and owner-created, with unlock counts. 409 for a game without a server backend.",
   path_docs=GAME, returns=LIST("BrowserGameAchievement"))

op("browserGames.createAchievement", "POST", "me/github-games/{id}/achievements", client=C, fn="CreateAchievement",
   doc="Owner: creates an achievement (201). 409 for a taken key or a game without a server backend.",
   path_docs=GAME, body="CreateBrowserGameAchievementRequest", returns="BrowserGameAchievement")

op("browserGames.updateAchievement", "PUT", "me/github-games/{id}/achievements/{achievementId}", client=C, fn="UpdateAchievement",
   doc="Owner: changes an owner-created achievement; declared ones belong to the game's script.",
   path_docs=ACH, body="UpdateBrowserGameAchievementRequest", returns="BrowserGameAchievement")

op("browserGames.deleteAchievement", "DELETE", "me/github-games/{id}/achievements/{achievementId}", client=C, fn="DeleteAchievement",
   doc="Owner: deletes an owner-created achievement.",
   path_docs=ACH, returns=NOCONTENT)

op("browserGames.getLeaderboards", "GET", "me/github-games/{id}/leaderboards", client=C, fn="GetLeaderboards",
   doc="Owner: the game's leaderboards, inactive ones included. 409 for a game without a server backend.",
   path_docs=GAME, returns=LIST("BrowserGameLeaderboard"))

op("browserGames.createLeaderboard", "POST", "me/github-games/{id}/leaderboards", client=C, fn="CreateLeaderboard",
   doc="Owner: creates a leaderboard (201). 409 for a taken key or a game without a server backend.",
   path_docs=GAME, body="CreateBrowserGameLeaderboardRequest", returns="BrowserGameLeaderboard")

op("browserGames.updateLeaderboard", "PUT", "me/github-games/{id}/leaderboards/{leaderboardId}", client=C, fn="UpdateLeaderboard",
   doc="Owner: changes a leaderboard; unset fields are left alone.",
   path_docs=LB, body="UpdateBrowserGameLeaderboardRequest", returns="BrowserGameLeaderboard")

op("browserGames.deleteLeaderboard", "DELETE", "me/github-games/{id}/leaderboards/{leaderboardId}", client=C, fn="DeleteLeaderboard",
   doc="Owner: deletes a leaderboard.",
   path_docs=LB, returns=NOCONTENT)

op("browserGames.resetPlayerElo", "DELETE", "me/github-games/{id}/players/{playerId}/elo", client=C, fn="ResetPlayerElo",
   doc="Owner: puts one player's rating in the game back to the starting rating.",
   path_docs={**GAME, "playerId": ("PlayerId", "The player's account id.")}, returns="BrowserGameEloReset")

# ---------------------------------------------------------------------------------------------
# Operations: limits and remote objects (GitHubGameRemoteObjectsController)
# ---------------------------------------------------------------------------------------------

op("browserGames.getLimits", "GET", "me/github-games/{id}/limits", client=C, fn="GetLimits",
   doc="Owner: the game's upload limits and usage, the account's hosting allowance, and remote-object limits: what a publish checks before sending anything.",
   path_docs=GAME, returns="BrowserGameLimits")

op("browserGames.findMissingRemoteObjects", "POST", "me/github-games/{id}/remote-objects/missing", client=C, fn="FindMissingRemoteObjects",
   doc="Owner: which objects the package's remote index pins the game has not uploaded, and whether they fit. Nothing is written; 413 for an index over 16 MB.",
   path_docs=GAME, body=BYTES, body_doc="The package's starhermit-remote.json, as is.",
   returns="BrowserGameRemoteObjectsMissing")

op("browserGames.putRemoteObject", "PUT", "me/github-games/{id}/remote-objects/{name}", client=C, fn="PutRemoteObject",
   doc="Owner: uploads one remote object whole, or one part with Content-Range (in order, each at most maxPartBytes). 201 stored, 200 already held, 202 after a part; 409 with receivedBytes for a part that does not continue what was received; 413 over a limit; 422 when the bytes do not match the name; 451 for a taken-down object.",
   path_docs={**GAME, "name": ("Name", "The object's SHA-256, hex, with .z for a zlib stream of the file.")},
   body=BYTES, body_doc="The object's bytes, or one part of them.",
   params=[header("Content-Range", "bytes start-end/total for a part; unset to send the whole object.", name="ContentRange"),
           header("X-Remote-File-Size", "The inflated file's size, required for a .z object.", name="RemoteFileSize")],
   returns="BrowserGameRemoteObjectUpload")

op("browserGames.pruneRemoteObjects", "POST", "me/github-games/{id}/remote-objects/prune", client=C, fn="PruneRemoteObjects",
   doc="Owner: releases now every object the game holds that neither its deployed version nor the body lists, without waiting out retention; players on an older version lose what only it listed.",
   path_docs=GAME, body=BYTES, body_doc="Optionally the starhermit-remote.json of the version about to be published; empty to keep only what the deployed version lists.",
   returns="BrowserGameRemoteObjectPrune")

# ---------------------------------------------------------------------------------------------
# Preview, external links, ahead-of-time builds
# ---------------------------------------------------------------------------------------------

model("BrowserGamePreviewImage", "An image sent inline.", [
    field("contentType", STR, "Its media type."),
    field("base64", STR, "Its bytes, base64."),
])

model("BrowserGamePreviewGap", "Something a game's page or manifest lacks.", [
    field("item", STR, "manifest, name, launch, cover or icon."),
    field("message", STR, "What is missing."),
    field("docsUrl", STR, "The documentation page that explains it."),
])

model("BrowserGamePreview", "What submitting a URL would add.", [
    field("kind", STR, "github or url."),
    field("url", STR, "The normalised URL."),
    field("displayName", STR, "The name the game would get."),
    field("launchPath", STR, "The page it would open.", opt=True),
    field("hasManifest", BOOL, "Whether a starhermit.txt was found."),
    field("cover", "BrowserGamePreviewImage", "Cover art, when it has any.", opt=True),
    field("icon", "BrowserGamePreviewImage", "Icon, when it has one.", opt=True),
    field("missing", LIST("BrowserGamePreviewGap"), "What is missing."),
])

request("PreviewBrowserGameRequest", "A game URL to preview.", [
    field("url", STR, "A github.com repository URL or a hosted page URL."),
    field("launchPath", STR, "Page to open for a game without a starhermit.txt.", opt=True),
])

model("BrowserGameExternalLink", "An external link a game declares, and its review.", [
    field("id", STR, "The link's id in the manifest."),
    field("url", STR, "The URL."),
    field("status", STR, "pending, approved, rejected or revoked."),
    field("autoReason", STR, "Why an automatic check decided it.", opt=True),
    field("note", STR, "The reviewer's note.", opt=True),
])

model("AotBuild", "One ahead-of-time build of a WebAssembly module.", [
    field("compilerVersion", STR, "Compiler version."),
    field("target", STR, "Target, e.g. windows-x86_64."),
    field("state", STR, "pending, signed, interpret (the module runs interpreted) or failed."),
    field("attempts", INT, "Attempts made."),
    field("maxAttempts", INT, "Attempts allowed."),
    field("lastError", STR, "Why the last attempt failed.", opt=True),
    field("builtAt", TIME, "When it was built.", opt=True),
    field("moduleKey", STR, "The built artefact's key.", opt=True),
])

model("AotModule", "A WebAssembly module the game ships, and its builds.", [
    field("path", STR, "The module's path in the game."),
    field("wasmSha256", STR, "SHA-256 of the module, hex."),
    field("builds", LIST("AotBuild"), "Its builds."),
])

model("AotStagedUpdate", "An update held back until its modules are built.", [
    field("state", STR, "waiting, or failed when publishing it went wrong."),
    field("kind", STR, "bundle or repo: where the update came from."),
    field("commitSha", STR, "The commit it was made from.", opt=True),
    field("engineVersion", STR, "The engine release it pins.", opt=True),
    field("createdAt", TIME, "When it was held."),
    field("promoteBy", TIME, "When it goes live at the latest."),
    field("unfinished", INT, "Builds still to finish."),
    field("lastError", STR, "Why its promotion failed.", opt=True),
    field("modules", LIST("AotModule"), "Its modules."),
])

model("AotStatus", "A game's ahead-of-time builds.", [
    field("enabled", BOOL, "Whether the platform builds ahead of time."),
    field("modules", LIST("AotModule"), "The live game's modules."),
    field("staged", "AotStagedUpdate", "The update being held, if any.", opt=True),
])

op("browserGames.preview", "POST", "me/github-games/preview", client=C, fn="Preview",
   doc="Reads what submitting a URL would add - name, launch page, cover and icon inline - and what is missing, without adding it. Shares the submission rate limit (429).",
   body="PreviewBrowserGameRequest", returns="BrowserGamePreview")

op("browserGames.getLinks", "GET", "me/github-games/{id}/links", client=C, fn="GetLinks",
   doc="Owner: lists the external links the game declares and their review status. Only platform staff approve them.",
   path_docs=GAME, returns=LIST("BrowserGameExternalLink"))

op("browserGames.getAotStatus", "GET", "me/github-games/{id}/aot", client=C, fn="GetAotStatus",
   doc="Owner: reads the game's ahead-of-time WebAssembly builds and any update held back for them.",
   path_docs=GAME, returns="AotStatus")

op("browserGames.promoteStagedUpdate", "POST", "me/github-games/{id}/aot/staged/promote", client=C, fn="PromoteStagedUpdate",
   doc="Owner: publishes the held update now; unfinished modules run interpreted until they are built. 404 when nothing is held.",
   path_docs=GAME, returns="AotStatus")

op("browserGames.discardStagedUpdate", "DELETE", "me/github-games/{id}/aot/staged", client=C, fn="DiscardStagedUpdate",
   doc="Owner: drops the held update, leaving the live game as it is. 404 when nothing is held.",
   path_docs=GAME)
