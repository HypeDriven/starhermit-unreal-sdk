"""Sign-in and session operations: public-key registration and challenge sign-in, refresh, sign-out,
emailed-link redemption (AuthController), and realtime connection tickets (RealtimeTicketsController).

Not mapped, because they are browser pages rather than API calls: GET auth/public-key/verify,
GET auth/public-key/revoke/confirm, GET auth/oauth/link/confirm, GET auth/games/{id}/sign-in,
GET auth/oauth/{provider}/authorize and GET auth/oauth/{provider}/callback. The hand-written
FStarhermitAuthApi builds the flows that store a session on top of the operations here."""
from dsl import *


# ---------------------------------------------------------------------------------------------
# Tokens
# ---------------------------------------------------------------------------------------------

model("AuthTokens", "A rotated session: the new access token and the refresh token that replaces the one sent.", [
    field("accessToken", STR, "Bearer access token (JWT)."),
    field("refreshToken", STR, "Refresh token; the one exchanged for it is now spent."),
])

model("PublicKeySignIn", "The session a completed public-key challenge starts.", [
    field("userId", GUID, "The account signed in."),
    field("accessToken", STR, "Bearer access token (JWT)."),
    field("refreshToken", STR, "Refresh token for the new session."),
])

model("PublicKeyRegistrationVerified", "A redeemed registration link: the key is attached and a session started with it.", [
    field("userId", GUID, "The account the key was attached to (created if the address had none)."),
    field("keyId", GUID, "The attached public key."),
    field("accessToken", STR, "Bearer access token (JWT)."),
    field("refreshToken", STR, "Refresh token for the new session."),
])

model("GameSignInRedirect", "Where to send the player back to their game.", [
    field("redirectUrl", STR, "The game's return URL carrying a freshly minted launch token. Treat it as a secret."),
])

model("RealtimeConnectionTicket", "A one-time, seconds-lived credential for opening a realtime socket.", [
    field("ticket", STR, "Pass as ?ticket= on the WebSocket handshake. Single use."),
    field("expiresIn", INT, "Seconds until it expires."),
])

# ---------------------------------------------------------------------------------------------
# Public-key registration and revocation by emailed link
# ---------------------------------------------------------------------------------------------

request("PublicKeyRegistrationRequest", "Starts attaching a public key to the account that owns an email address.", [
    field("email", STR, "The account's email address; the verification link is sent there."),
    field("keyType", STR, "Key algorithm, e.g. ed25519."),
    field("keyData", STR, "Base64 public key material."),
    field("userId", GUID, "The account expected to own the address, when the caller knows it.", opt=True),
])

model("PublicKeyRegistrationReceipt", "A registration accepted and waiting for its emailed link to be opened.", [
    field("registrationId", GUID, "The pending registration."),
    field("email", STR, "Where the verification link went."),
    field("emailSent", BOOL, "False when the email was queued for retry rather than sent immediately."),
    field("deferralReason", STR, "Why it was queued, when it was.", opt=True),
    field("message", STR, "Human-readable summary."),
])

request("KeyRevocationRequest", "Asks to revoke every public key on the account that owns an address.", [
    field("email", STR, "The account's email address; the confirmation link is sent there."),
])

model("KeyRevocationRequestReceipt", "The same answer whatever the address belonged to.", [
    field("message", STR, "Human-readable summary."),
])

model("EmailedKeyRevocationResult", "What a redeemed revocation link revoked.", [
    field("revoked", INT, "Number of keys revoked."),
    field("sessionsEnded", INT, "Number of sessions those keys had started that were ended."),
])

model("IdentityLinkConfirmation", "A held OAuth identity link, now completed.", [
    field("provider", STR, "The provider whose identity was linked."),
    field("linked", BOOL, "Always true."),
])

# ---------------------------------------------------------------------------------------------
# Challenge sign-in
# ---------------------------------------------------------------------------------------------

request("PublicKeyChallengeRequest", "Names the registered key to sign in with.", [
    field("keyType", STR, "Key algorithm, e.g. ed25519."),
    field("keyData", STR, "Base64 public key material."),
])

model("PublicKeyChallengePayload", "The document the key signs. The server verifies the signature over its own serialisation of this payload (PascalCase members in this order, timestamps verbatim), so the timestamps are kept as received text.", [
    field("challengeId", GUID, "The challenge."),
    field("fingerprint", STR, "Fingerprint of the key it was issued for."),
    field("issuer", STR, "Issuer."),
    field("audience", STR, "Audience."),
    field("expiry", STR, "When the challenge expires, as the server wrote it (ISO 8601)."),
    field("nonce", STR, "Random nonce (base64)."),
    field("clientTimestamp", STR, "When the challenge was issued, as the server wrote it (ISO 8601)."),
])

model("PublicKeyChallenge", "A sign-in challenge for a registered key.", [
    field("challengeId", GUID, "Send back with the signature."),
    field("payload", "PublicKeyChallengePayload", "What to sign."),
    field("expiresIn", INT, "Seconds the challenge stays valid."),
])

request("PublicKeyChallengeCompletion", "A signed challenge.", [
    field("challengeId", GUID, "The challenge being answered."),
    field("signature", STR, "Base64 signature over the canonical payload bytes."),
    field("keyType", STR, "Key algorithm."),
    field("keyData", STR, "Base64 public key material."),
])

request("RefreshTokenRequest", "A refresh token to exchange or revoke.", [
    field("refreshToken", STR, "The refresh token."),
])

# ---------------------------------------------------------------------------------------------
# OAuth and game sign-in
# ---------------------------------------------------------------------------------------------

model("OAuthProvider", "A sign-in provider this deployment offers.", [
    field("provider", STR, "Provider key, used in auth/oauth/{provider}/authorize."),
    field("displayName", STR, "Label for a sign-in button."),
    field("authorizeUrl", STR, "Route that starts the browser flow."),
    field("linksExistingAccountsByEmail", BOOL, "Whether signing in with it can recognise an existing account by its verified email."),
])

request("GameSignInCompleteRequest", "Where the game asked to be returned to.", [
    field("returnUrl", STR, "The game's return URL; must be one the game allows.", opt=True),
])

# ---------------------------------------------------------------------------------------------
# Operations
# ---------------------------------------------------------------------------------------------

op("auth.beginPublicKeyRegistration", "POST", "auth/public-key/register", client="Auth", fn="BeginPublicKeyRegistration", cred="none",
   doc="Starts registering a public key; it is attached only once the link emailed to the address is redeemed (202). Answers 429 with Retry-After when the address or IP sent one recently, 400 for unusable key material and 403 when the userId does not own the address.",
   body="PublicKeyRegistrationRequest", returns="PublicKeyRegistrationReceipt")

op("auth.verifyPublicKeyRegistration", "POST", "auth/public-key/verify", client="Auth", fn="VerifyPublicKeyRegistration", cred="none",
   doc="Redeems a registration link's token: attaches the key and starts a session with it. 400 for an unknown, expired, used or re-addressed token; 403 when the account is suspended.",
   params=[q("token", STR, "The token from the emailed link.", opt=False)],
   returns="PublicKeyRegistrationVerified")

op("auth.requestKeyRevocation", "POST", "auth/public-key/revoke-request", client="Auth", fn="RequestKeyRevocation", cred="none",
   doc="Emails a link that revokes every public key on the account owning the address. Always 202 with the same body; rate limited (429).",
   body="KeyRevocationRequest", returns="KeyRevocationRequestReceipt")

op("auth.confirmKeyRevocation", "POST", "auth/public-key/revoke/confirm", client="Auth", fn="ConfirmKeyRevocation", cred="none",
   doc="Redeems a revocation link's token: revokes every active key on the account and ends their sessions. Issues no session; 400 for an unusable token.",
   params=[q("token", STR, "The token from the emailed link.", opt=False)],
   returns="EmailedKeyRevocationResult")

op("auth.requestChallenge", "POST", "auth/public-key/challenge", client="Auth", fn="RequestPublicKeyChallenge", cred="none",
   doc="Issues a sign-in challenge for a registered key. 400 when the key is unknown or revoked; rate limited (429).",
   body="PublicKeyChallengeRequest", returns="PublicKeyChallenge")

op("auth.completePublicKeyAuthentication", "POST", "auth/public-key/complete", client="Auth", fn="CompletePublicKeyChallenge", cred="none",
   doc="Answers a challenge with its signature and starts a session. 401 for an expired challenge, bad signature or unusable key; 403 when the account is suspended; rate limited (429).",
   body="PublicKeyChallengeCompletion", returns="PublicKeySignIn")

op("auth.refresh", "POST", "auth/refresh", client="Auth", fn="ExchangeRefreshToken", cred="none", idempotent=False,
   doc="Exchanges a refresh token for a new access and refresh token; the one sent is spent. 401 when it is invalid, expired or reused (the session is over).",
   body="RefreshTokenRequest", returns="AuthTokens")

op("auth.logout", "POST", "auth/logout", client="Auth", fn="RevokeRefreshToken", cred="none",
   doc="Revokes a refresh token, ending its session. Answers 200 with no body whether or not the token was live.",
   body="RefreshTokenRequest")

op("auth.getOAuthProviders", "GET", "auth/oauth/providers", client="Auth", fn="GetOAuthProviders", cred="none",
   doc="Lists the OAuth providers this deployment can sign in with, in display order.",
   returns=LIST("OAuthProvider"), unwrap="providers")

op("auth.completeGameSignIn", "POST", "auth/games/{gameId}/complete", client="Auth", fn="CompleteGameSignIn",
   doc="Mints a launch token for a signed-in player and returns the game's return URL carrying it. 404 for an unknown game; other refusals carry the game service's status.",
   path_docs={"gameId": ("GameId", "The game's id.")},
   body="GameSignInCompleteRequest", returns="GameSignInRedirect")

op("auth.confirmIdentityLink", "POST", "auth/oauth/link/confirm", client="Auth", fn="ConfirmIdentityLink", cred="none",
   doc="Redeems an identity-link email's token, attaching the held OAuth identity to the account. 400 for an unusable token; 409 when the identity can no longer be linked.",
   params=[q("token", STR, "The token from the emailed link.", opt=False)],
   returns="IdentityLinkConfirmation")

op("auth.issueConnectionTicket", "POST", "realtime/connection-tickets", client="Auth", fn="IssueConnectionTicket",
   doc="Exchanges the caller's bearer token for a one-time, seconds-lived ticket that opens a realtime socket (?ticket=). The ticket carries the caller's own claims.",
   returns="RealtimeConnectionTicket")
