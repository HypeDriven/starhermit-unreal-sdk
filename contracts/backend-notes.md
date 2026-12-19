# Contract notes

Findings from mapping this plugin against the backend (`../starhermit`, 2026-12-19). The backend is
authoritative for wire compatibility, so the plugin follows it as it is; these are the places where
doing so costs a client more than it should, and the places where the reference Unity SDK and the
backend disagree.

## For the platform team

1. **Challenge signatures are verified against the server's own serialisation.** The client must
   rebuild `ChallengePayload` in PascalCase, in declaration order, with System.Text.Json's default
   escaping (`+` in the base64 nonce becomes `+`). Returning the exact bytes to sign would remove
   the coupling. (Same finding as the Unity SDK's notes.)
2. **WebSocket handshake refusals are invisible to engine clients.** Refusals that happen before the
   upgrade (games 403/409/410, relay 403, voice 403 for a lapsed seat) reach a WebSocket client - the
   engine's included - as a generic connection error without a status, so a client cannot tell "your
   seat is gone" from "the network dropped". A close frame with a 4xxx code after accepting would be
   distinguishable.
3. **`POST chat/conversations` answers 401 when the service refuses the caller.** A 401 means "your
   credential is invalid" to every client pipeline, which then spends a token refresh on it; 403 is
   the status for "not allowed".
4. **Voice join on an unknown room answers 400, not 404**, and leave always answers 204.
5. **Sending a chat message has two rate limits with two shapes**: the platform limiter's 429 with
   `Retry-After`, and the service's own window as 400 "Rate limit exceeded." One 429 would let a client
   back off correctly.
6. **Some routes serialise EF entities directly** (`SoftwareTitle`, `SoftwareBuild`, `Publisher`,
   `PublisherMember`, `AchievementDefinition`, entitlements, relay sessions). The relay answer includes
   every participant row, departed ones too, with their `connectionId`. DTOs would keep internal
   columns off the wire and stop schema changes leaking into the contract.
7. **`POST publisher` answers 201 with no body** (`CreatedAtAction(..., null)`), so the caller must
   re-read to learn the new publisher's id.
8. **The games socket writes `presence` and `error` frames without the web serializer options** while
   its other frames are camelCase. The member names happen to coincide today.
9. **Errors are mostly prose.** Machine-readable `code` members exist on limit, moderation and
   generation refusals; elsewhere a client can only match on status. (Same finding as the Unity SDK.)
10. **`revoked` means two things**: a count from `POST auth/public-key/revoke/confirm`, a key list from
    `DELETE me/public-keys/...`. (Same finding as the Unity SDK.)
11. **`POST leaderboards/{id}/submit` is still routed but always answers 410.** Every SDK has to keep or
    drop a method that cannot succeed; removing the route would settle it.
12. **QR sign-in's `requestId` is a secret under an innocent name.** Elsewhere a request id is a support
    reference meant to be logged; this one lets its holder claim the sign-in.

## Where the Unity SDK lags the backend

This plugin follows the backend in each case.

- **Everything since 2026-10-26.** Guilds, AI Crew, Plucks, QR sign-in, performance telemetry, external
  links, ahead-of-time builds and the sales, monetization and performance reports.
- **Voice events.** The relay sends `{"event":"voice.<name>","data":{...}}`; the Unity voice
  connection reads a `type` member and so never decodes them. It also predates protocol v2.
- **Relay reconnection.** The backend removes a player from the relay when their socket ends and
  refuses the next handshake until they rejoin; Unity rejoins only after a successful handshake, so its
  relay cannot reconnect. This plugin rejoins during the backoff, before the handshake.
- **Game socket.** Unity does not handle `membership`, `resumed`, `paused` or `abandoned` frames and
  never sends `?build=`.
- **Game upload.** Unity never sends `mode=merge` and ignores the ready frame's `apply`.
- **Operation ids.** The generator maps one operation per route, so where Unity has two ids for one
  route (`createDirectConversation`/`createGroupConversation`, `download`/`downloadIfChanged`,
  `uploadRemoteObject`/`uploadRemoteObjectPart`) this plugin has one (`chat.createConversation`,
  `cloudSaves.download`, `browserGames.putRemoteObject`).
