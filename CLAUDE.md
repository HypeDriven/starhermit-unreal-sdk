# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

An **Unreal Engine 5 plugin** (`Plugins/Starhermit`, one Runtime module named `Starhermit`) giving
Unreal games typed, asynchronous access to the Starhermit REST v1 and WebSocket v1 APIs - the
backend at `../starhermit`. It is the Unreal counterpart of the Unity SDK at
`../starhermit-unity-sdk`, which is the reference design: same operation ids, same classification
of not-for-client routes, same pipeline rules (refresh, retries, redaction, tickets).

The plugin is implemented: 340 of the backend's 417 operations are mapped to typed methods, the 6
WebSocket routes have connection classes and the other 71 are classified with reasons (0 unmapped);
826 unit tests pass. `spec.md` describes what the plugin does; this file describes how to work on it.

## Commands

```bash
./tools/verify.sh                    # the whole gate: drift check, tests (C++17 + C++20), integration check, coverage
./tools/verify.sh --skip-coverage    # same without the backend checkout
python3 tools/generate_sdk.py        # schema/*.py -> Generated/ C++ (models, codecs, clients) + generated tests
python3 tools/generate_sdk.py --check
./tools/test.sh                      # compile engine-independent code against tests/stubs with g++, run tests
./tools/test.sh Pipeline             # only tests whose "Suite.Name" contains the filter (substring)
./tools/check-integration.sh         # syntax-only check of Integration/ against tests/engine-stubs
python3 tools/generate_coverage.py --check   # non-zero exit if any backend operation is unmapped
```

The backend checkout is found at `../starhermit` or `$STARHERMIT_BACKEND`.

**No Unreal Engine is needed to verify most of this plugin.** Everything outside
`Source/Starhermit/{Public,Private}/Integration/` is engine-independent C++ that uses only UE *core* types
(FString, TArray, TMap, TOptional, TSharedPtr, TFunction, FDateTime, multicast delegates) and the
reflection macros. `tests/stubs/CoreMinimal.h` provides those types (mirroring UE semantics that
matter - `FString ==` and `TMap<FString,...>` keys are case-insensitive, as in the engine) and
turns `USTRUCT`/`UPROPERTY`/`GENERATED_BODY` into nothing, so `tools/test.sh` compiles every such
file with `-std=c++17 -Wall -Wextra -Werror` and runs the unit tests. The stubs ship with nothing.
**If you use a UE core API the stubs lack, add its real signature to the stubs** - never an API the
engine does not have, or code that compiles here will not compile in the editor.

`Integration/` holds the only code that needs the engine: the FHttpModule transport, the
WebSockets-module socket, the FTSTicker scheduler, the ISocketSubsystem UDP socket, UE_LOG,
`UStarhermitSubsystem`, settings, Blueprint nodes and the module. (It is not called `Engine/` because
that would shadow the engine's own `Engine/...` include paths.) It is only syntax-checked here, by
`tools/check-integration.sh`, against hand-written declarations of the engine APIs in
`tests/engine-stubs` - which prove consistency with the plugin's own types, not with the engine.
**If you call a new engine API there, declare it in `tests/engine-stubs` with its real signature.**
Keep it thin: adapters only, no protocol decisions.

Never run two `tools/test.sh` at once on the same build directory; set `STARHERMIT_BUILD_DIR` to
separate them.

## Architecture

### Generated clients from schema/

`schema/*.py` describes every REST operation and model in a small Python DSL (`schema/dsl.py`
documents it). `tools/generate_sdk.py` emits:

- `Public/Generated/StarhermitModels.h` - every model as a `USTRUCT(BlueprintType)` plus
  `StarhermitReadJson`/`StarhermitWriteJson` codec overloads (`Private/Generated/StarhermitModels.cpp`).
- `Public/Generated/Starhermit<Client>Api.h` - one typed client per `client(...)` in
  `schema/clients.py`; each operation is one method returning `FStarhermitRequestHandle` and calling
  back once with `TStarhermitResult<T>`.
- `Public/Generated/StarhermitApiSet.h` - the aggregate `FStarhermitClient` derives from.
- `tests/unit/Generated/GeneratedApiTests.cpp` - drives every operation through the real pipeline
  against a fake transport (verb, URL, credential, body, response decoding) and every model through
  its codec.

Never edit `Generated/` by hand. Clients marked `extends=True` (Auth, Game, GameServer) get a
`...ApiBase` class and a hand-written subclass in `Public/Api/` that adds multi-request flows.

### The request pipeline is the only place decisions are made

`FStarhermitRestClient` (`Core/StarhermitRestClient.*`) owns credential selection, the single
coordinated refresh (`FStarhermitSessionManager`), retry eligibility and budget, error typing,
redaction and telemetry. Service clients only build an `FStarhermitRequest` with
`FStarhermitRequest::Make(TEXT("area.op"), TEXT("VERB"), TEXT("route/{x}"), {Args})`. **Never make a
pipeline decision in a service client.**

`tools/generate_coverage.py` finds operations by scanning C++ for exactly that `Make(TEXT(...),
TEXT(...), TEXT(...))` call with three literals; a route built any other way reads as unmapped.

### Sockets share one state machine

`FStarhermitConnection` (`Sockets/`) owns credentials, connecting, the bounded queue while
(re)connecting, reconnection and close-code policy. Every handshake (each reconnect too) fetches a
fresh connection ticket and sends it as `?ticket=` with no Authorization header; only a 404 from the
ticket endpoint falls back to the token. Launch-scoped sockets buy the ticket with the launch token.
Reconnection stops on 1008/1009/1011/4001/4003 and on a 401/403 while reauthenticating.

### Hand-written flows sit on top of generated operations

`Api/StarhermitAuthApi` (public-key sign-in and the canonical challenge bytes, OAuth redirect
completion, sign-out), `Api/StarhermitGameApi` (`MintLaunchToken`, `WithLaunchToken`) and
`Api/StarhermitGameServerApi` (server-token exchange) call generated operations and put tokens into
the session manager or the scoped-credential store. Tokens never travel back to game code.
`StarhermitClient` wires the refresh call to the generated `auth.refresh` operation.

### Voice

`Sockets/StarhermitVoiceConnection` implements spec/voice-protocol.html end to end, built from plain
classes in `Voice/` (codecs, AES-256-GCM datagrams and the replay window, VAD, codec ladder, receive
monitor, jitter buffer) that take explicit timestamps so they test deterministically. The codecs are
pinned by the spec's test vectors (`tests/unit/VoiceCodecTests.cpp`); if the backend's `VoiceCodec`
changes, those vectors change with it.

### JSON

`FStarhermitJsonValue` (not the engine's `FJsonValue`, which stores numbers as doubles and loses
64-bit ids, and cannot tell a missing member from null). Codecs are generated code, not reflection.
Unknown members are ignored; the raw body stays reachable through the result's response info.

## Schema conventions (for adding or changing operations)

- **The backend is the source of truth**: the controller action and the DTO it returns. Read the
  success return of the action (and any helper it calls). `NoContent()`/`Ok()` with no value ->
  `returns=NOCONTENT`. `Ok(new { a, b })` -> a model with members `a`, `b`. The Unity SDK
  (`../starhermit-unity-sdk/Packages/com.starhermit.sdk/Runtime`) is a naming reference; reuse its
  operation id when it maps the same route, so both SDKs share ids.
- The backend uses ASP.NET's default JSON: camelCase members, **enums as integers** unless the enum
  type carries `[JsonConverter(typeof(JsonStringEnumConverter))]` (then strings), dictionary keys
  verbatim, nulls written.
- Types: `Guid` -> GUID, `DateTime/DateTimeOffset` -> TIME, `long` -> INT64, `int` -> INT,
  `double/decimal/float` -> DOUBLE, `bool` -> BOOL, `JsonElement`/`object`/game-owned documents ->
  JSON, `Dictionary<string,T>` -> MAP(T), lists -> LIST(T). Nullable members -> `opt=True`.
- Op ids are `area.camelCase`; `fn` is the PascalCase method name, unique within its client.
- Paged responses (`items` + `totalCount`/`total` + `page` + `pageSize`) -> `PAGE("Item")`.
  `Ok(new { things = list })` with one member -> `returns=LIST("Thing"), unwrap="things"`.
- Credentials: `[AllowAnonymous]` -> `cred="none"` (`"optional"` when the action reads the user if
  present). Routes under `games/{slug}` a launch token may reach -> `cred="client"` on the Game
  client, or `"client-optional"` when a signed-out player may read them too; owner-only routes -> `"account"`; dedicated-server routes -> `"server"`.
- Raw request bodies (`Request.Body`) -> `body=BYTES` (caller supplies bytes and content type) or
  `body=JSON`. Binary downloads (`File(...)`) -> `returns=BYTES`.
- Model names are PascalCase nouns without `Dto`, unique across all of schema/; prefix generic
  names with their area (`ChatParticipant`, not `Participant`).
- Work on one area in isolation (other people may be editing other modules):
  `python3 tools/generate_sdk.py --modules clients,<area> --out-root build/<you>` then
  `STARHERMIT_GEN_ROOT=build/<you> STARHERMIT_BUILD_DIR=build/<you>/build tools/test.sh Generated`
  and `python3 tools/generate_coverage.py --generated-root build/<you> --controllers XController.cs`.

## Invariants

- One callback per operation, always - success, failure or cancellation.
- Single-threaded: everything runs on the game thread; adapters must deliver callbacks there.
  No locks, no static mutable state (function-local `static const` values are fine).
- Secrets never reach a log, an error, telemetry or a saved asset. Redaction is structural by name
  (`FStarhermitRedactor`): extend its lists rather than filtering values at call sites.
- Server-authoritative decisions are never recomputed locally; limits are read from responses.
- Engine-independent code must compile as C++17 (UE 5.0-5.2) and C++20 (5.3+); verify.sh builds both.
- Every UPROPERTY type must be one UHT accepts (no TOptional, no nested containers): the generator
  already leaves those as plain C++ members, so follow it in hand-written USTRUCTs.
- `spec.md` describes shipped behaviour; update it in the same change. Version history belongs in
  `CHANGELOG.md`.
