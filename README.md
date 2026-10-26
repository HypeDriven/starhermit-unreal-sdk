# Starhermit Unreal Engine SDK

Typed, asynchronous Unreal Engine 5 plugin for the Starhermit platform: authentication, profile,
friends, chat, voice (protocol v2), catalog, entitlements, cloud saves, achievements, leaderboards,
authoritative games, realtime rooms, peer relay, moderation, reports, analytics and publishing.

Every client-facing operation of REST API v1 - player, game-owner and publisher alike - is mapped to a
typed method, and all six WebSocket protocols have a connection class. Coverage is checked against the
backend's controllers by `tools/generate_coverage.py`, not by hand:

| | |
| --- | --- |
| API operations | 336 |
| Mapped to typed SDK methods | 273 |
| WebSocket routes, each served by a connection class | 6 |
| Classified (browser pages, server-to-server hooks, routes not built on the backend) | 57 |
| Unmapped | 0 |

The classification of not-for-client routes is the Unity SDK's (`../starhermit-unity-sdk`), so the
two SDKs agree on what "covered" means; see [`Docs/api-coverage.md`](Docs/api-coverage.md).

## Install

Copy `Plugins/Starhermit` into your project's `Plugins/` folder (or add this repository as a
submodule there) and regenerate project files. Unreal Engine 5.0 or newer; one Runtime module,
`Starhermit`, depending on the engine's HTTP, WebSockets, Sockets and DeveloperSettings modules.
Configure the endpoint and your game's slug in **Project Settings > Plugins > Starhermit**.

```cpp
#include "Integration/StarhermitSubsystem.h"
#include "StarhermitClient.h"

TSharedPtr<FStarhermitClient> Client = UStarhermitSubsystem::Get(this)->GetClient();

FStarhermitLeaderboardScoreSubmission Submission;
Submission.Score = 1250;
Client->Leaderboards().SubmitScore(LeaderboardId, Submission,
	[](const TStarhermitResult<FStarhermitLeaderboardEntry>& Result)
	{
		if (Result.IsOk()) UE_LOG(LogTemp, Log, TEXT("Rank %d"), Result.GetValue().Rank);
		else UE_LOG(LogTemp, Warning, TEXT("%s"), *Result.GetError().ToString());
	});

// Per-game routes, optionally with the game's launch token instead of the account session.
Client->Game(TEXT("chess")).MintLaunchToken();
Client->Game(TEXT("chess")).WithLaunchToken().GetInfo([](const auto& Result) { /* ... */ });

// Voice protocol v2: feed 20 ms / 16 kHz frames in, pull per-speaker playout out.
TSharedRef<FStarhermitVoiceConnection> Voice = Client->CreateVoiceConnection(RoomId);
Voice->Connect();
Voice->SubmitCapturedFrame(Samples);
```

Blueprints get `UStarhermitSubsystem` (sign-in state, OAuth URL and redirect completion, sign-out,
session events) and latent nodes for the common calls - profile, game info, launch token, scores,
leaderboard pages, achievements, friends, cloud saves, clock sync. Every model is a
`USTRUCT(BlueprintType)`.

## Design in one screen

- **Generated typed clients.** `schema/*.py` describes every operation and model once;
  `tools/generate_sdk.py` emits the USTRUCT models, their JSON codecs and the service clients, plus a
  test per operation that drives it through the real pipeline. Multi-step flows (public-key sign-in,
  OAuth redirects, launch and server tokens) are hand-written on top.
- **One pipeline decides.** Credentials, the single coordinated refresh (a `401` buys one refresh and
  one replay), bounded jittered retries of idempotent requests only, typed errors carrying the
  server's code and the limit in force, and structural redaction all live in `FStarhermitRestClient`.
- **Credentials are separate.** Account session, game-scoped launch tokens and the dedicated-server
  token live in different stores; none substitutes for another. Sockets present a fresh single-use
  connection ticket on every handshake, bought with the credential the socket acts as.
- **Exact JSON.** `FStarhermitJsonValue` keeps number text (64-bit ids survive, unlike the engine's
  double-based `FJsonValue`) and tells a missing member from `null`.
- **Voice protocol v2, all of it.** Codecs pinned to the specification's test vectors, silence
  suppression with pre-roll, the sender codec ladder, per-speaker jitter buffers with concealment,
  receive-side codec adaptation, keepalive, held-seat reconnection and the AES-256-GCM UDP transport.
- **Engine adapters only at the edge.** HTTP, WebSockets, timers, logging and UDP are interfaces;
  `Integration/` implements them with FHttpModule, the WebSockets module, FTSTicker, UE_LOG and
  ISocketSubsystem. Everything else is engine-independent C++.

## Verify

```bash
./tools/verify.sh
```

No Unreal Engine is needed: the engine-independent code (everything but `Integration/`) is compiled
with g++ as C++17 and C++20 against small UE type stubs in `tests/stubs` and runs 677 unit tests; the
integration code gets a syntax-only check against stubbed engine APIs; and the coverage gate checks
every backend operation. What that cannot prove is listed in [spec.md](spec.md#17-verification).

## Documentation

- [spec.md](spec.md) - what the plugin does
- [CLAUDE.md](CLAUDE.md) - how to work on it
- [CHANGELOG.md](CHANGELOG.md)
- [contracts/backend-notes.md](contracts/backend-notes.md) - contract findings for the platform team

MIT licensed; see [LICENSE](LICENSE).
