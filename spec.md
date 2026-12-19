# Starhermit Unreal Engine SDK

Status: **implemented**, version 0.2.0. This document describes what the plugin does today.

Plugin: `Plugins/Starhermit` (`Starhermit.uplugin`), one Runtime module `Starhermit`.
API baseline: Starhermit REST API v1 and WebSocket API v1, inventoried from the backend source on
2026-12-19 (through guilds and ally drop-in, AI Crew, Plucks, QR sign-in, performance telemetry,
external links, ahead-of-time builds, addressed realtime frames and negotiated game frame limits).

## 1. What this is

An Unreal Engine 5 plugin that gives a game typed, asynchronous access to every client-facing feature
of the Starhermit platform. It ships:

- Sign-in (public key, OAuth redirect, emailed-link redemption), session persistence through an
  injected token store, and one coordinated token refresh.
- Typed REST clients for all 340 client-facing operations: player, social, catalog, game, game owner
  and publisher.
- Six WebSocket connections: chat, voice (protocol v1 and v2), authoritative game sessions, realtime
  rooms, peer relay and streamed game uploads.
- Engine integration: a `UGameInstanceSubsystem`, project settings, Blueprint latent nodes, and
  adapters over FHttpModule, the WebSockets module, FTSTicker, UE_LOG and ISocketSubsystem.
- 826 unit tests that run without the engine, a syntax check of the engine integration against
  stubbed engine APIs, and a coverage gate that fails when a backend operation has no mapping.

The SDK does not implement platform rules locally. Authorization, entitlements, membership, scores,
ranks, game outcomes, limits and storage budgets stay server-authoritative.

## 2. Compatibility

- Unreal Engine 5.0 and newer (`EngineVersion` 5.0.0). The engine-independent code compiles as both
  C++17 (UE 5.0-5.2) and C++20 (5.3+); the module sets no standard of its own.
- Module dependencies: Core, CoreUObject, Engine, DeveloperSettings (public); HTTP, WebSockets,
  Sockets (private).
- REST base defaults to `https://api.starhermit.com/api/v1/`; the WebSocket base is derived from it
  (`wss://<host>/ws/v1/`) unless set.
- Every request sends `Accept: application/json`, `X-Starhermit-SDK-Version` and
  `User-Agent: Starhermit-Unreal-SDK/<version> [suffix]`.

## 3. Layout

```text
Plugins/Starhermit/
  Starhermit.uplugin
  Source/Starhermit/
    Starhermit.Build.cs
    Public/ and Private/
      Core/         JSON, text encodings, errors and results, platform seams, options, session,
                    retry policy, redaction, the request pipeline, the service base
      Generated/    models + codecs, one typed client per service, FStarhermitApiSet (do not edit)
      Api/          hand-written flows: FStarhermitAuthApi, FStarhermitGameApi, FStarhermitGameServerApi
      Sockets/      FStarhermitConnection and the six protocol connections
      Voice/        v2 codecs, AES-256-GCM UDP datagrams, VAD, codec ladder, jitter buffer
      Integration/  engine adapters, UStarhermitSubsystem, UStarhermitSettings, Blueprint nodes, module
      StarhermitClient.h
schema/             the operation and model schema the Generated/ code is produced from
tools/              generate_sdk.py, generate_coverage.py, test.sh, check-integration.sh, verify.sh
tests/              unit tests, UE core stubs, engine API stubs
contracts/          coverage manifest, operation inventory, backend notes
Docs/api-coverage.md
```

## 4. Programming model

### 4.1 The client

`FStarhermitClient::Create(Options)` validates options and builds a client without I/O;
`Initialize()` loads a stored session. Inside the engine, `UStarhermitSubsystem` does both from
`UStarhermitSettings` with the engine adapters, and exposes it as `GetClient()`;
`Reconfigure` rebuilds it with extra adapters (token store, signer, telemetry).

Service accessors (from the generated `FStarhermitApiSet`): `Auth()`, `Me()`, `Friends()`, `Chat()`,
`Voice()`, `Relay()`, `Software()`, `Entitlements()`, `Activity()`, `Ratings()`, `Wishlist()`, `Guilds()`, `Crew()`, `Plucks()`,
`CloudSaves()`, `Achievements()`, `Leaderboards()`, `Games()`, `Game(Slug)`, `GameServer(Slug)`,
`RealtimeRooms()`, `BrowserGames()`, `Publishers()`, `Time()`, `EngineReleases()`.

Connection factories: `CreateChatConnection`, `CreateVoiceConnection`, `CreateGameConnection`,
`CreateRealtimeConnection`, `CreateRelayConnection`, `CreateGameUploadConnection`.

`SendRaw` sends any request through the same pipeline, for routes a deployment adds before the SDK
types them and for the classified routes. `Shutdown()` cancels every request and closes every
connection; destruction does the same. Two clients run side by side; there is no static mutable state.

### 4.2 Calls, results and threading

Each operation returns an `FStarhermitRequestHandle` and calls back exactly once with a
`TStarhermitResult<T>`: a value or an `FStarhermitError`, never both. Cancelling through the handle
completes the call with a `Cancelled` error. Optional query parameters and headers go in a generated
`F...Params` struct; every such operation also has an overload without it.

Everything runs on the game thread: the adapters deliver HTTP, WebSocket, UDP and timer callbacks
there, and the SDK takes no locks.

Operations whose route answers `204` (or an empty `Ok()`) return `FStarhermitNoContent`. Binary
downloads return `FStarhermitBinary` (bytes, content type, file name, ETag, `bNotModified`). Documents
whose shape the game or the server owns (session results, settings values, signaling payloads) are
`FStarhermitJsonValue`.

### 4.3 Errors

`FStarhermitError.Kind` is `Api`, `Transport`, `Timeout`, `Cancelled`, `Serialization`, `Protocol` or
`FeatureUnavailable`. An API refusal carries the status, the server's message, the machine-readable
`ErrorCode` (`rate_limited`, `cloud_save_quota_exceeded`, ...), the request id, `RetryAfterSeconds`,
`Limit`/`Used`/`LimitKey` from the body, `Price` on a `402 purchase_required`, validation errors by field, `CurrentETag` on a `412`, and the
redacted, size-capped body. `IsQuotaExceeded()` covers `413` and `507`: a quota, never an outage.

`code` is redacted by name (OAuth authorization codes travel under it), so the API's own error code is
read from the raw body, and only when it has the snake_case shape of an error code.

### 4.4 Models and JSON

Every model is a `USTRUCT(BlueprintType)` with `UPROPERTY`s and generated
`StarhermitReadJson`/`StarhermitWriteJson` codecs - no reflection-based mapping. JSON goes through
`FStarhermitJsonValue`, which keeps number text exact (64-bit ids survive), distinguishes a missing
member from `null`, and makes every lookup safe (a missing path reads as Missing). Unknown members are
ignored; the result's response info keeps status, request id and headers.

On read-only models an absent string, GUID, list or map reads as empty and an absent timestamp as
zero ticks; absent numbers, booleans and nested models are `TOptional` (C++ only, since Blueprints
cannot hold one). On request models every optional member is a `TOptional` and is omitted when unset;
a `bClear...` flag sends an explicit `null` where a PATCH distinguishes "clear" from "leave alone".
Enumerations stay strings or integers exactly as the wire carries them, so a value a newer deployment
adds is never lost.

## 5. Configuration

`FStarhermitOptions`: API and WebSocket addresses, game slug, request and connect timeouts, refresh
leeway, retry settings (attempts, base and maximum delay, jitter, Retry-After cap, a per-client retry
budget), outbound queue and message size caps, diagnostic body cap, `bAllowInsecureTransport`,
User-Agent suffix, log level, and the adapters: HTTP transport, scheduler, WebSocket factory, token
store, logger, telemetry sink, signer, UDP socket factory.

`UStarhermitSettings` (Project Settings > Plugins > Starhermit) holds the non-secret part. Insecure
transport is refused outside development, and ignored entirely in shipping builds; it never disables
certificate validation. Tokens and keys never reach a config file, an asset or a log.

## 6. Transport

### 6.1 REST

`FStarhermitRestClient` builds the URL (path parameters and query values URL-encoded over UTF-8),
attaches the credential the request names, sends through the transport, and classifies the answer.

Retries: only connection failures, timeouts, `408`, `429`, `500`, `502`, `503` and `504`, only for
idempotent requests (GET/PUT/DELETE, or a POST that opts in), with exponential backoff and jitter,
honouring `Retry-After` up to a cap, and drawing on a per-client retry budget so several callers cannot
turn one outage into a storm. `403`, `404`, `409`, `412`, `413`, `507` and validation failures are never
retried. A `304` is a success only for a request that sent a validator.

### 6.2 Sessions and refresh

`FStarhermitSessionManager` holds the account session and coordinates refresh: a token within the
leeway of expiry is refreshed before use; one refresh runs at a time and every concurrent caller waits
for it; the rotated pair is stored before anyone resumes. A `401` on an account request buys exactly
one coordinated refresh and one replay. A definitive refusal of the refresh (`400`, `401`, `403`,
`404`) ends the session and raises `OnSessionExpired` once; a network failure keeps it. The refresh
goes through the typed `auth.refresh` operation, anonymously and never retried.

### 6.3 WebSockets

All six connections share `FStarhermitConnection`: states `Disconnected`, `Connecting`, `Connected`,
`Reconnecting`, `Closing`, `Faulted`; a bounded queue while (re)connecting; size caps; connect timeout.

Every handshake - each reconnect too - presents a fresh single-use connection ticket
(`POST realtime/connection-tickets`) as `?ticket=` with no `Authorization` header. A socket acting as a
launch token buys its ticket with the launch token, so the ticket carries that token's game scope.
Only a `404` from the ticket endpoint (a deployment that predates tickets) falls back to the token in
the header and `?access_token=`. A dedicated-server socket uses its server token directly. Reconnection
uses jittered backoff and stops on close codes 1008, 1009, 1011, 4001 and 4003, and on a `401`/`403`
while reauthenticating.

## 7. Authentication

`Auth()` maps the whole client-facing `/auth` surface - registration, emailed-link redemption by POST
(verification, key revocation, identity link), public-key challenge and completion, refresh,
sign-out, OAuth providers, game sign-in completion and connection tickets - and adds:

- `SignInWithPublicKey`: challenge, sign through an injected `IStarhermitSigner`, complete, adopt.
  The SDK never generates or stores a private key.
- `CanonicalChallengePayload`: the exact bytes the server verifies - its own .NET serialisation of
  the payload (PascalCase members in declaration order, timestamps as received, strings escaped the way
  System.Text.Json's default encoder escapes them, so a `+` in the base64 nonce is `+`).
- `BuildAuthorizeUrl` / `CompleteOAuthRedirect`: open the authorize URL in a browser; the platform
  redirects with the token pair in the URL fragment, which `CompleteOAuthRedirect` adopts.
- `VerifyRegistrationAndSignIn`, `RefreshSession`, `AdoptSession`, and `SignOut`, which forgets the
  session locally first and revokes the refresh token best-effort.

QR sign-in is a set of operations, not a flow: the new device calls `StartQrSignIn` with its public key,
shows the request id and match number, polls `GetQrSignInStatus`, and once approved signs in with
`SignInWithPublicKey`; a signed-in device calls `ScanQrSignIn`, then `ApproveQrSignIn` with the number or
`DenyQrSignIn`. `GetRegistrationStatus` follows an emailed registration the same way.

Flows report an `FStarhermitSessionInfo` (user id, authentication method, expiry); tokens stay inside
the session manager.

## 8. Account, social and voice

- `Me()`: profile, language, terms (anonymous read, acceptance), avatar, public profiles and avatars,
  identities, privacy, presence heartbeat, public keys (list, register, revoke, revoke all, revoke the
  current key). `Entitlements()`, `Achievements()` (unlocks, unlock) and `Activity()` (own feed).
- `Friends()`: requests, friends list with permitted presence, removal.
- `Chat()`: conversations, invitations, joinable rooms, participants, read markers, unread totals,
  paged messages, send, edit, delete. `FStarhermitChatConnection` raises typed events for messages,
  conversations, participants, reads, chat invites, game invites, guild invites and changes, and AI Crew
  changes (updated, hosted billing stopped), an unknown-frame fallback, and
  a resynchronize event after a reconnect.
- `Voice()`: rooms - create, join-or-create for a conversation, list, read, join, leave, mute, the
  host's server mute, close.
- `Guilds()`: create, read, rename, delete, logo, roles, ownership, invites, leave and removal, guild
  mates' presence, and `JoinMember`, which issues the ticket `RealtimeRooms().AllyJoin` redeems.
- `Crew()`: the account's AI Crew members, their pictures, and `CreateSession`, which mints a crew token:
  a launch token whose subject is the crew member. To play as one, give that token to a second client
  (`GetCredentials().SetLaunchToken`) and use its launch-scoped calls and sockets, starting with
  `RealtimeRooms().WithLaunchToken(Slug).CrewJoin`. Voice sockets have no launch-scoped form here, so a
  crew member cannot speak in voice through this SDK.
- `Plucks()`: balance, history, buying access to a game, and confirming or cancelling the orders games
  create. Spending needs an OAuth session, which the server enforces.

### 8.1 Voice connection (protocol v1 and v2)

`FStarhermitVoiceConnection` asks for `?proto=2` by default and decodes every relay event
(`voice.roster`, `participant_joined`, `participant_left`, `participant_away`, `mute_changed`,
`deafened`, `speaking`, `rtc`, `session`, `pong`, `uplink`) into typed delegates. Control frames:
mute, deafen, speaking, directed rtc signaling, `ping`, `receive {minCodec}`, `transport {udp}`.

Audio: `SubmitCapturedFrame` takes 20 ms of 16 kHz mono. Silence is not sent (RMS above
max(0.01, 3 x noise floor), 300 ms hold, the frame before the onset sent first and marked). Frames are
v2-framed (version, codec with marker bit, little-endian sequence counting frames sent) and encoded with
the codec the sender ladder picks - starting at mu-law, stepping down on uplink loss over 3%, a round
trip 200 ms above its minimum or a refused send (at most every 2 s), and up after 10 s clean. The four
codecs (PCM16, mu-law 16 kHz, IMA ADPCM 16 kHz, IMA ADPCM 8 kHz with the specified resampling) match
the specification's test vectors bit for bit.

Received frames (`[16-byte sender id][frame]`, .NET GUID layout) are decoded, raised on
`OnAudioReceived`, and fed to a per-speaker jitter buffer (`PullPlayout`): target
clamp(40 + 3J, 40, 200) ms with J the RFC 3550 jitter, playout starting at a marked frame, a frame
dropped when 60 ms over target, gaps concealed at 0.6 then 0.3 of the last frame. Every 5 s, loss or
late frames over 5% raise the minimum delivered codec; 15 s clean lowers it.

Liveness: a ping every `pingIntervalMs`; 6 s of hearing nothing reopens the socket. Reconnects at
0.5, 1, 2, 4, 8, 15, 15 s, then give up and report; from the second attempt the room is rejoined over
REST first, because the held seat may have lapsed. Mute, deafen and the receive floor are restated on
every connect.

UDP: when `voice.session` offers `udp` and the options carry a UDP socket factory, the connection
probes with authenticated pings every second, moves audio to UDP and asks for UDP downlink after the
first pong, and returns to the WebSocket after 3 s without one. Datagrams are AES-256-GCM sealed exactly
as the relay expects (type, connection id, little-endian counter as AAD; nonce = direction || counter),
opened in the specified order (length, type, connection id, 64-counter replay window, then the tag),
and only an authenticated datagram moves the window. The AES-GCM implementation is portable C++
checked against the FIPS-197 and NIST GCM vectors and an independent implementation.

## 9. Catalog, ownership, activity and storage

- `Software()`: titles, title, free claim (`402` when not free), builds, launch, signed download URL.
- `Activity()`: launches, playtime (own, friends, external), external launches and library links,
  owned external software (paged), game feed, personal, friends and public feeds, a game's achievement
  activity (`activity/achievements`).
- `Ratings()` (rate, aggregate query with friends' average, reviews), `Wishlist()`.
- `CloudSaves()`: metadata, download (ETag; `If-None-Match` answers `bNotModified` without a body),
  upload of `{dataBase64}` with optional `If-Match` / `If-None-Match` so a write that lost to another
  device fails with `412` instead of overwriting, and delete. A game's launch token may read and write
  its own slot (`CloudSaves().WithLaunchToken(Slug)`); deleting needs the account session.
- `Achievements()` (definitions of a title), `Leaderboards()` (definitions, ranked pages). `SubmitScore`
  and its Blueprint node remain for source compatibility, but the platform retired client submission: they
  always fail with `410 client_scores_retired`.

## 10. Authoritative games

`Game(Slug)` covers metadata and standing, launch tokens, achievements, leaderboards, linked
achievements, sessions (list, read, recovery, leave, AI), queues and matchmaking (all or named queues,
status, cancel), invites, replays, controls, the player settings document (whole and per key), and
moderation (discovery, checks and polling, decision lookup, flags, takedown feed), reports (file,
list own), Plucks (access, items, creating and reading an order the player then confirms), checking a
declared external link before opening it, and performance telemetry (register a settings profile, report
samples, read a recommendation). Leaderboards and Pluck items are readable signed out. The owner's diagnostics and webhooks on the game's route always use the account session.

`WithLaunchToken()` returns a client that authorises with the game's launch token; `MintLaunchToken`
stores one. The backend's scope fence, not the SDK, decides what a launch token may call.
`RealtimeRooms()`, `Relay()` and `CloudSaves()` take a launch token the same way through
`WithLaunchToken(Slug)`.

`GameServer(Slug).SignIn(RefreshKey)` exchanges the deployment's refresh key (sent as
`X-Starhermit-Refresh-Key`, redacted) for a server token kept in the scoped store, used by the server
operations (reconciling sessions, the paid-order delivery feed).

`FStarhermitGameConnection` sends `{"type":"cmd","data":...}` commands and realtime input and raises
game frames, achievements, presence, errors, membership, `resumed` (with `lostMs`), `paused` and
`abandoned` (which stops reconnection). It never resends a command after an ambiguous drop.
An optional `MaxMessageBytes` is declared as `?maxMessage=`; a frame the server drops for exceeding the
limit raises `OnFrameTooLarge`.

## 11. Realtime rooms and peer relay

`RealtimeRooms()`: create, browse, join by code, joined rooms, own room, invites, quick-join, read,
update (compare-and-swap on the revision; `409` on a stale one), open, start, leave, seats, results,
matchmaking, ally drop-in by ticket and crew join. `FStarhermitRealtimeConnection` sends chat, ready and event frames and binary payloads,
and raises roster, presence, result and peer frames plus binary payloads attributed by the 16-byte
sender prefix, and players dropping in beside an ally or leaving (`OnAllyJoined`, `OnAllyLeft`). The
server sends a fresh roster first on every connection; a result or a closed room
stops reconnection.

Opened with `bAddressedFrames` (`?proto=2`), a host can name who receives a frame: `SendHostPayload`,
`SendEventTo` and `SendChatTo`, at most 100 participants. A malformed address is refused locally, because
the server closes the socket for one. The host of such a socket sends all its binary through
`SendHostPayload`, which adds the header the server expects.

For hosted AI Crew, the owner's game publishes each seat's tools and observations and answers its actions
with the `SendAgent*` methods and `OnAgentSeated`, `OnAgentAction` and `OnAgentLeft`. The SDK carries these
frames; checking an action against the game's rules is the game's job.

`Relay()`: list, create, read, join, close. `FStarhermitRelayConnection` carries opaque binary both
ways; since the backend removes a player from the relay when their socket ends, it rejoins over REST
during each reconnect backoff, before the handshake.

## 12. Browser games and publishing

`BrowserGames()` covers submission, claims, listing, art (icon, cover, banner), release notes, bundle
and folder upload, URL moves, removal and restore, transfers as pending offers (incoming, outgoing,
accept, decline, cancel), disabling a game and minting an owner pass, per-game limits, platform-hosted
remote objects (missing-object query, whole or `Content-Range` part upload, prune), live sessions, owner
achievements and leaderboards, rating resets, moderation policy, flags and reviews with evidence
downloads, player reports, container logs and crashes, the built analytics reports (sales, monetization and
performance included), previewing a URL before submitting it, the review status of external links, Pluck
prices, items and sales, and ahead-of-time builds. An update held until its WebAssembly is compiled comes
back `bStaged`; `GetAotStatus`, `PromoteStagedUpdate` and `DiscardStagedUpdate` follow it.

`FStarhermitGameUploadConnection` streams a bundle over `ws/v1/game-upload`: it waits for the server's
`ready` (mode and allowance), refuses locally an archive over the allowance, streams chunks paced by
acknowledgements, and publishes only when it sends `complete`; a drop or an abort leaves the live game
untouched.

`Publishers()` covers publishers, members, titles, upload targets, build finalisation, analytics,
entitlement grants and revocations, and achievement and leaderboard definitions. Uploading to the
signed storage targets goes through `FStarhermitRestClient::SendSigned`, which sends no SDK credential.

## 13. Server time

`SynchronizeClock` reads `GET time` with the local clock, credits half the round trip to the reading,
and records the offset; `GetServerNow` applies it. Advisory only.

## 14. Security and privacy

- HTTPS and WSS outside an explicitly declared development endpoint; never in a shipping build.
- Redaction is structural - by header, query-parameter and JSON member name at every depth - so a
  credential the SDK has never seen is still removed: tokens, tickets, keys, signatures, signed URLs,
  join codes, QR sign-in request ids and poll secrets, webhook secrets, the server refresh-key header and the voice UDP key. URL fragments are
  dropped from logs.
- The plugin ships no store that claims to be secure: the default token store is in memory; a game
  supplies a platform store through `Reconfigure`.
- Account session, launch tokens and the server token are separate types in separate stores.
- No telemetry by default; an injected sink receives operation id, duration, status family, retries,
  request id and outcome - never URLs, bodies or player content.

## 15. Reliability and lifecycle

The subsystem shuts the client down with the game instance. Retries and reconnects share the client's
retry budget. `GetDiagnostics()` reports sign-in state and token expiry, in-flight requests, retries,
refreshes, the last error, each connection's state, queue depth and reconnect count, and the clock.

## 16. Generation and coverage

`schema/*.py` (DSL documented in `schema/dsl.py`) describes 340 operations, 345 models and 25
clients. `tools/generate_sdk.py` writes `Generated/` and `tests/unit/Generated/GeneratedApiTests.cpp`;
`--check` fails on drift. `tools/generate_coverage.py` reads the backend's controllers exactly as the
Unity SDK's tool does and the plugin's C++ (`FStarhermitRequest::Make(TEXT(id), TEXT(verb),
TEXT(route))` calls) and writes `contracts/coverage-manifest.json`, `contracts/api-v1-operations.json`
and `Docs/api-coverage.md`. Of 417 backend operations, 340 are mapped, 6 are WebSocket routes served by
connection classes, and 71 are classified with a reason: browser pages and redirects, server-to-server
hooks, staff and operator routes, engine release publishing and ahead-of-time artefacts, the game host's nginx callbacks, and routes the backend has not built (generation, and the
analytics reports and event ingestion that answer 501). `--check` fails on any unmapped operation and on
any SDK mapping to a route the backend lacks.

## 17. Verification

### 17.1 What runs here

`tools/verify.sh` runs, without Unreal Engine:

- **Generation drift check**: the committed generated code equals what the schema produces.
- **826 unit tests**, compiled with g++ as C++17 and again as C++20 (`-Wall -Wextra -Werror`) against
  `tests/stubs/CoreMinimal.h`, a stand-in for the UE core types that mirrors the semantics code could
  depend on (case-insensitive `FString ==` and `TMap<FString,...>` keys):
  - 340 generated operation tests: every operation through the real pipeline against a fake
    transport, checking verb, URL, credential, body and response decoding.
  - 345 generated model tests: every model's codec on a fully populated document, and write/read
    round trips for request models.
  - 141 hand-written tests: JSON, text encodings, redaction, retry, the pipeline (refresh coordination,
    one replay, concurrent refresh sharing, retries, Retry-After, typed errors, cancellation,
    credentials), the socket state machine (tickets, fallback, queueing, reconnection, policy closes,
    timeouts), all six protocols, voice codecs against the specification's vectors, AES-GCM against
    NIST vectors and an independent implementation, VAD, codec ladder, jitter buffer, receive
    adaptation, voice keepalive, reconnection and UDP, sign-in flows, tokens and the client.
- **Integration syntax check**: `Integration/` compiled `-fsyntax-only` against hand-written
  declarations of the engine APIs it uses (`tests/engine-stubs`), with UHT's `Super`/`ThisClass`
  injected.
- **Coverage gate** against the backend checkout.

### 17.2 What needs Unreal Engine

Not verified here, because no engine is installed:

- UnrealHeaderTool over the plugin's `USTRUCT`/`UCLASS`/`UENUM` declarations (345 models plus the
  types, settings, subsystem and Blueprint nodes) and a real module build on any platform.
- The engine adapters against the real engine APIs: the stubs mirror UE 5.x signatures as documented,
  so a signature that differs in some engine version is not caught. FHttpModule timeout reporting is
  inferred from elapsed time for version independence.
- Runtime behaviour inside the engine: HTTP, WebSockets and UDP through the engine's own stacks, game-
  thread delivery, the subsystem lifecycle and the Blueprint nodes in a graph.
- Any live deployment: no test here talks to a running backend.

Until an engine build has run, platform support should be described as intended rather than
qualified.

## 18. Sources of truth and maintenance

Behaviour is derived, in priority order, from the backend source in `../starhermit` (controllers,
services, WebSocket handlers and the `spec/` pages), then the Unity SDK as the reference design. Where
the two SDKs differ because the Unity SDK lags the backend, this plugin follows the backend and the
difference is recorded in `contracts/backend-notes.md`.

Any API change means: update `schema/`, regenerate, run `tools/verify.sh`, and release under semantic
versioning - additive operations and fields are a minor release, a source-breaking change a major one.

## Keeping this document current

This file describes **what the plugin does today**, in the present tense; version history belongs in
`CHANGELOG.md`. A change that alters observable behaviour - an operation, a wire format, a retry,
refresh, redaction or reconnection rule, a socket frame, an adapter - updates the affected section in
the same change. Counts come from the generator, the coverage manifest and the test run: regenerate
rather than guess. `CLAUDE.md` explains how to work in the repository.
