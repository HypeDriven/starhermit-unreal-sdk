"""Every service client the plugin exposes, declared in one place so that area modules only add
models and operations. FStarhermitClient derives from the generated FStarhermitApiSet, which has
one accessor per client below: Client->Leaderboards(), Client->Game(TEXT("chess")), ...

Clients marked extends=True have a hand-written subclass in Public/Api/Starhermit<Name>Api.h that
adds flows which are more than one request (sign-in, launch tokens, server tokens)."""
from dsl import client

client("Auth", "Sign-in and session management: OAuth, public-key registration and challenge sign-in, refresh, sign-out, emailed-link redemption and connection tickets.", extends=True)
client("Me", "The signed-in account: profile, privacy, avatar, language, terms, linked identities, presence and public keys.")
client("Friends", "Friend requests and the friends list, with the presence each friend lets the caller see.")
client("Chat", "Conversations, invitations, read markers and messages. Live events arrive on FStarhermitChatConnection.")
client("Voice", "Voice rooms: create, list, join, leave, mute and close. Audio flows over FStarhermitVoiceConnection.")
client("Relay", "Peer relays bound to a game session or realtime room. Payloads flow over FStarhermitRelayConnection.", credential_member=True)
client("Software", "The software catalog: titles, builds, launches and signed downloads.")
client("Entitlements", "What the signed-in account owns.")
client("Activity", "Launches, playtime, activity feeds and linked external libraries.")
client("Ratings", "Ratings and reviews.")
client("Guilds", "Guilds: the guild, roster and roles, logo, invites, and dropping in beside a guild mate. Live events arrive on FStarhermitChatConnection.")
client("Crew", "The AI Crew members the account owns, and the tokens that bring one into a game.")
client("Plucks", "The signed-in account's Plucks (the platform currency): balance, history, game access and the orders games ask it to approve.")
client("Wishlist", "The signed-in account's wishlist.")
client("CloudSaves", "Versioned cloud saves: metadata, conditional upload and download, delete.", credential_member=True)
client("Achievements", "Achievement definitions and the signed-in account's unlocks.")
client("Leaderboards", "Leaderboard definitions, entries with server-assigned ranks, and score submission.")
client("Games", "Routes that span games, such as the cross-game invite inbox. Per-game routes live on Game(slug).")
client("Game", "Everything one authoritative game exposes to a player: metadata, launch tokens, sessions, matchmaking, invites, replays, controls, settings, moderation, reports, Pluck orders, external links, performance telemetry, and the owner's webhook and diagnostics tools on the game's own route.\n\nOperations marked as game-scoped carry this client's credential: the account session by default, or the game's launch token after WithLaunchToken().",
       scope=[("slug", "Slug", "The game's slug.")], credential_member=True, extends=True, accessor="Game")
client("GameServer", "A dedicated game server's view of its game, authorised by a server token exchanged from the deployment's refresh key.",
       scope=[("slug", "Slug", "The game's slug.")], extends=True, accessor="GameServer")
client("RealtimeRooms", "Realtime rooms: create, browse, join, invite, quick-join, seats, start and results. Live traffic flows over FStarhermitRealtimeConnection.", credential_member=True)
client("BrowserGames", "Platform-hosted browser games and their owner tools: submission, hosting, uploads, art, release notes, transfers, disabling, remote objects, moderation policy and queues, player reports, analytics, Pluck prices and sales, ahead-of-time builds and container output.")
client("Publishers", "Publisher accounts: members, titles, builds, analytics, entitlements and achievement and leaderboard definitions.")
client("Time", "Reads the server clock. FStarhermitClient::SynchronizeClock builds an offset estimate on top of it.")
client("EngineReleases", "The engine releases the developer wiki publishes: what a script game pins with engine.version, and where each runtime is downloaded from.")
