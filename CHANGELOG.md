# Changelog

All notable changes to this plugin are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the plugin uses semantic versioning:
additive API and endpoint coverage is a minor release, a source-breaking change is a major one.

## [0.2.0] - 2026-12-19

Level with the backend as of 2026-12-19: 417 operations - 340 mapped to typed methods, 6 WebSocket
routes served by connection classes, 71 classified, 0 unmapped.

### Added

- **Guilds** (`Guilds()`): guilds, rosters and roles, logos, invites, presence, and dropping in beside a
  guild mate (`JoinMember`, then `RealtimeRooms().AllyJoin`). Guild events on the chat socket.
- **AI Crew** (`Crew()`): crew members, pictures and crew tokens; `RealtimeRooms().CrewJoin`; hosted-crew
  `agent-*` frames on the realtime socket; crew events on the chat socket.
- **Plucks** (`Plucks()`, and on `Game`, `GameServer` and `BrowserGames`): balance and history, paid game
  access, item orders and their delivery feed, prices and sales. `FStarhermitError::Price` carries the
  price of a `402 purchase_required`.
- **Sign-in**: QR sign-in operations, registration status, and whether a game offers StarHermit sign-in.
- **Games**: performance profiles, samples and recommendations; checking an external link.
- **Owner tools**: URL preview, external-link status, ahead-of-time build status, promoting or discarding
  a held update, and the sales, monetization and performance analytics reports.
- **Realtime socket**: addressed host frames (`bAddressedFrames`, `?proto=2`), ally joined and left.
- **Game socket**: `MaxMessageBytes` (`?maxMessage=`) and `OnFrameTooLarge`.
- New members on existing models: display names on leaderboard entries and room participants, crew markers
  on room and voice participants, `alliesMayJoin` on rooms, last use, origin and approving key on public
  keys, `clientLabel` on key registration, and the staged state of a bundle push.

### Changed

- A game's leaderboards, the shared-game list and release notes are readable signed out.
- QR sign-in request ids and poll secrets are redacted.

### Deprecated

- `Leaderboards().SubmitScore` and the Submit Leaderboard Score node: the platform retired client score
  submission, so both always fail with `410 client_scores_retired`.

## [0.1.0] - 2026-10-26

First release, level with the backend as of 2026-10-26: 336 operations - 273 mapped to typed
methods, 6 WebSocket routes served by connection classes, 57 classified, 0 unmapped.

### Added

- **Plugin and engine integration.** `Starhermit.uplugin` with one Runtime module;
  `UStarhermitSubsystem` (a game-instance subsystem owning the client), `UStarhermitSettings`
  (Project Settings > Plugins > Starhermit), Blueprint latent nodes for profile, game info, launch
  tokens, scores, leaderboard pages, achievements, friends, cloud saves and clock sync, and adapters
  over FHttpModule, the WebSockets module, FTSTicker, UE_LOG and ISocketSubsystem.
- **Typed REST clients** for every client-facing operation - player, social, catalog, games, game
  owners and publishers - generated from `schema/` with USTRUCT models and hand-rolled JSON codecs.
  Includes the operations added to the backend since the Unity SDK's 2026-10-10 baseline: voice
  join-or-create and server mute, game disable and owner pass, banner art, tags and links on game
  details, game transfers as offers, platform-hosted remote objects and per-game limits, achievement
  activity, cloud-save delete, player language, game sign-in completion, engine releases, and the
  moderation, report and analytics routes.
- **Request pipeline**: credentials (account, launch token, server token), one coordinated refresh
  and one replay per `401`, bounded jittered retries of idempotent requests with a per-client budget,
  typed errors with the server's code and limits, structural redaction, telemetry hook, cancellation.
- **Sign-in flows**: public key with the server's canonical challenge bytes, OAuth redirect
  completion, emailed-link redemption, refresh, sign-out; launch-token minting and launch-scoped
  clients (games, rooms, relays, cloud saves); dedicated-server token exchange.
- **WebSockets**: chat, voice, game sessions, realtime rooms, relay and game upload, sharing one state
  machine with a fresh connection ticket per handshake, bounded queues and close-code policy.
- **Voice protocol v2**: the four codecs (pinned to the specification's test vectors), frame header and
  sequencing, silence suppression with pre-roll, sender codec ladder, per-speaker jitter buffers with
  concealment, receive-side codec adaptation, keepalive, held-seat reconnection with REST rejoin, and
  the AES-256-GCM UDP transport with replay protection.
- **Verification without the engine**: 677 unit tests (C++17 and C++20) against UE core type stubs,
  a syntax check of the engine integration against stubbed engine APIs, a generation drift check and
  the API coverage gate (`tools/verify.sh`).
