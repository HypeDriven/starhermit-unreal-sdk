"""The signed-in account: profile, language, terms, avatar, identities, privacy (MeController),
the terms document (TermsController), presence (PresenceController), public keys
(MePublicKeysController), and the account's entitlements, achievements and activity
(MeEntitlementsController, MeAchievementsController, MeActivityController)."""
from dsl import *


# ---------------------------------------------------------------------------------------------
# Profile and privacy
# ---------------------------------------------------------------------------------------------

model("AccountPrivacy", "Who may see each part of the account. Every member is a privacy level: 0 Private, 1 FriendsOnly, 2 Public. PUT replaces the whole document; a member left out takes the server's default.", [
    field("onlineStatus", INT, "Online status (default 1 FriendsOnly)."),
    field("currentlyPlaying", INT, "What the account is playing (default 1 FriendsOnly)."),
    field("recentLaunchActivity", INT, "Recent launches (default 1 FriendsOnly)."),
    field("hoursPlayed", INT, "Playtime (default 0 Private)."),
    field("recentDownloads", INT, "Recent downloads (default 0 Private)."),
    field("achievements", INT, "Achievements (default 1 FriendsOnly)."),
    field("friendDiscoverability", INT, "Who may find the account to befriend it (default 2 Public)."),
    field("profileVisibility", INT, "Who may see the profile and uploaded avatar (default 2 Public)."),
], write=True)

model("AccountProfile", "The signed-in account's own profile.", [
    field("id", GUID, "Account id."),
    field("username", STR, "Unique username."),
    field("nickname", STR, "Display nickname; display sites render nickname, else username.", opt=True),
    field("preferredLanguage", STR, "Language tag, e.g. en or fr-CA."),
    field("languagePreferenceConfirmed", BOOL, "Whether the user chose the language rather than it being defaulted."),
    field("email", STR, "Account email address."),
    field("metadata", STR, "Free-form JSON text the account stores.", opt=True),
    field("createdAt", TIME, "When the account was created."),
    field("updatedAt", TIME, "When the account last changed."),
    field("termsAcceptedHash", STR, "SHA-256 of the terms the account last accepted.", opt=True),
    field("termsAcceptedAt", TIME, "When it accepted them.", opt=True),
    field("currentTermsHash", STR, "SHA-256 of the current terms."),
    field("termsAcceptanceRequired", BOOL, "True until the current terms are accepted; other routes answer 403 terms_acceptance_required meanwhile."),
    field("privacy", "AccountPrivacy", "Stored privacy settings; unset when the account never saved any.", opt=True),
])

request("AccountProfileUpdate", "Profile changes; members left unset are unchanged.", [
    field("username", STR, "New username, 1-32 characters.", opt=True),
    field("email", STR, "New email address. Needs an OAuth session; clears email verification.", opt=True),
    field("metadata", STR, "JSON text of at most 4096 characters; empty clears it.", opt=True),
    field("nickname", STR, "New nickname; empty or whitespace clears it.", opt=True),
    field("preferredLanguage", STR, "Language tag of at most 64 characters.", opt=True),
])

model("AccountLanguage", "The account's language preference.", [
    field("preferredLanguage", STR, "Language tag, e.g. en."),
])

model("UserProfileSummary", "Another account's minimal public profile.", [
    field("id", GUID, "Account id."),
    field("username", STR, "Username."),
    field("nickname", STR, "Nickname, when set.", opt=True),
])

request("AvatarUpload", "A new avatar image.", [
    field("imageBase64", STR, "Base64 of a square PNG, at most 512x512 and 1 MB."),
])

# ---------------------------------------------------------------------------------------------
# Terms
# ---------------------------------------------------------------------------------------------

model("TermsDocument", "The authoritative terms of service.", [
    field("hash", STR, "SHA-256 of the text; send it to accept."),
    field("text", STR, "The exact terms text."),
])

request("TermsAcceptance", "Accepts a terms version.", [
    field("hash", STR, "The hash of the terms being accepted (from GET terms)."),
])

model("TermsAcceptanceRecord", "The account's recorded acceptance.", [
    field("termsAcceptedHash", STR, "The accepted terms hash."),
    field("termsAcceptedAt", TIME, "When they were accepted."),
])

# ---------------------------------------------------------------------------------------------
# Identities
# ---------------------------------------------------------------------------------------------

model("AccountIdentity", "An external identity linked to the account.", [
    field("id", GUID, "Identity id."),
    field("provider", STR, "Provider name."),
    field("providerUserId", STR, "The account's id at the provider."),
    field("createdAt", TIME, "When it was linked."),
    field("metadata", STR, "Free-form JSON text stored with it.", opt=True),
])

request("AccountIdentityLink", "A self-asserted identity for a provider that is not OAuth-managed.", [
    field("provider", STR, "Provider name (plain ASCII; OAuth providers are refused)."),
    field("providerUserId", STR, "The account's id at the provider."),
    field("metadata", STR, "Free-form JSON text to store with it.", opt=True),
])

# ---------------------------------------------------------------------------------------------
# Public keys
# ---------------------------------------------------------------------------------------------

model("AccountPublicKey", "A public key the account can sign in with; revoked keys stay listed.", [
    field("id", GUID, "Key id."),
    field("keyType", STR, "Key algorithm."),
    field("keyData", STR, "Base64 public key material."),
    field("label", STR, "The owner's name for it.", opt=True),
    field("fingerprint", STR, "Key fingerprint.", opt=True),
    field("createdAt", TIME, "When it was registered."),
    field("isRevoked", BOOL, "Whether it has been revoked."),
    field("revokedAt", TIME, "When it was revoked.", opt=True),
    field("lastUsedAt", TIME, "When it last signed in.", opt=True),
    field("lastUsedIp", STR, "The address it last signed in from.", opt=True),
    field("lastUsedUserAgent", STR, "The user agent it last signed in with.", opt=True),
    field("lastUsedLocation", STR, "Roughly where that was.", opt=True),
    field("metadata", STR, "Free-form metadata text.", opt=True),
    field("origin", STR, "qr for a key approved in a QR sign-in; empty for one attached directly.", opt=True),
    field("approvedByKeyId", GUID, "The key whose session approved this one; revoking that key revokes this one.", opt=True),
])

request("AccountPublicKeyRegistration", "A key to attach immediately.", [
    field("keyType", STR, "Key algorithm, e.g. ed25519."),
    field("keyData", STR, "Base64 public key material."),
    field("label", STR, "A name so the owner can tell keys apart.", opt=True),
])

model("PublicKeyRevocation", "What a revocation revoked.", [
    field("revoked", LIST("AccountPublicKey"), "The keys revoked by this call."),
    field("sessionsEnded", INT, "Sessions those keys had started that were ended."),
])

# ---------------------------------------------------------------------------------------------
# Entitlements, achievements, activity
# ---------------------------------------------------------------------------------------------

model("AccountEntitlement", "A title the account owns (revoked entitlements are not listed).", [
    field("id", GUID, "Entitlement id."),
    field("userId", GUID, "The owning account."),
    field("softwareTitleId", GUID, "The title owned."),
    field("grantedBy", STR, "Who or what granted it.", opt=True),
    field("grantedAt", TIME, "When it was granted."),
    field("isRevoked", BOOL, "Always false in this list."),
    field("revokedAt", TIME, "When it was revoked.", opt=True),
    field("revokedBy", STR, "Who revoked it.", opt=True),
])

model("UnlockedAchievement", "An achievement the account has unlocked.", [
    field("id", GUID, "The unlock record."),
    field("achievementDefinitionId", GUID, "The achievement definition."),
    field("key", STR, "Definition key."),
    field("name", STR, "Display name."),
    field("description", STR, "Description."),
    field("icon", STR, "Icon URL.", opt=True),
    field("points", INT, "Points awarded."),
    field("unlockedAt", TIME, "When it was unlocked."),
])

request("AchievementUnlockRequest", "The achievement to unlock.", [
    field("achievementDefinitionId", GUID, "The achievement definition."),
])

model("ActivityFeedItem", "One entry of an activity feed: a launch, external launch or download.", [
    field("id", GUID, "Entry id."),
    field("userId", GUID, "The account it belongs to."),
    field("username", STR, "That account's username."),
    field("type", STR, "Kind of activity."),
    field("timestamp", TIME, "When it happened (UTC)."),
    field("softwareTitleId", GUID, "The title involved, when any.", opt=True),
    field("titleName", STR, "That title's name.", opt=True),
    field("metadata", STR, "Extra JSON text.", opt=True),
])

# ---------------------------------------------------------------------------------------------
# Operations: profile
# ---------------------------------------------------------------------------------------------

op("me.getProfile", "GET", "me", client="Me", fn="GetProfile",
   doc="Reads the signed-in account's profile, including whether the current terms still need accepting. Reachable before the terms are accepted.",
   returns="AccountProfile")

op("me.updateProfile", "PATCH", "me", client="Me", fn="UpdateProfile",
   doc="Changes the profile fields that are set. 409 when the username, nickname or email is taken; 403 oauth_session_required for an email change from a non-OAuth session; rate limited (429).",
   body="AccountProfileUpdate")

op("me.getLanguage", "GET", "me/language", client="Me", fn="GetLanguage",
   doc="Reads only the account's language preference; a game launch token may read it.",
   returns="AccountLanguage")

op("terms.get", "GET", "terms", client="Me", fn="GetTerms", cred="none",
   doc="Reads the current terms of service and their hash. Anonymous.",
   returns="TermsDocument")

op("me.acceptTerms", "POST", "me/terms/accept", client="Me", fn="AcceptTerms",
   doc="Accepts the terms identified by the hash. 409 terms_version_mismatch when the hash is not the current one.",
   body="TermsAcceptance", returns="TermsAcceptanceRecord")

op("me.updateAvatar", "PUT", "me/avatar", client="Me", fn="UpdateAvatar",
   doc="Replaces the avatar. 400 unless the image is a square PNG of at most 512x512 and 1 MB.",
   body="AvatarUpload")

op("me.getAvatar", "GET", "me/avatar", client="Me", fn="GetAvatar",
   doc="Downloads the account's avatar PNG, or the generated default when none was uploaded.",
   returns=BYTES)

op("me.getUserAvatar", "GET", "users/{id}/avatar", client="Me", fn="GetUserAvatar",
   doc="Downloads another account's avatar PNG; the generated default when none was uploaded or their profile visibility excludes the caller. 404 for an unknown user.",
   path_docs={"id": ("UserId", "The account's id.")},
   returns=BYTES)

op("me.getUserProfile", "GET", "users/{id}/profile", client="Me", fn="GetUserProfile",
   doc="Reads another account's minimal profile. 403 when their profile visibility excludes the caller; 404 for an unknown user.",
   path_docs={"id": ("UserId", "The account's id.")},
   returns="UserProfileSummary")

op("me.getIdentities", "GET", "me/identities", client="Me", fn="GetIdentities",
   doc="Lists the external identities linked to the account.",
   returns=LIST("AccountIdentity"))

op("me.addIdentity", "POST", "me/identities", client="Me", fn="AddIdentity",
   doc="Links a self-asserted identity (201). 400 for an OAuth-managed provider, which only the OAuth flow may link; 409 when the identity is already linked.",
   body="AccountIdentityLink", returns="AccountIdentity")

op("me.removeIdentity", "DELETE", "me/identities/{identityId}", client="Me", fn="RemoveIdentity",
   doc="Unlinks an identity. 403 oauth_session_required for an OAuth-managed identity from a non-OAuth session; 404 when not found.",
   path_docs={"identityId": ("IdentityId", "The identity's id.")})

op("me.getPrivacy", "GET", "me/privacy", client="Me", fn="GetPrivacy",
   doc="Reads the privacy settings (defaults when never saved).",
   returns="AccountPrivacy")

op("me.updatePrivacy", "PUT", "me/privacy", client="Me", fn="UpdatePrivacy",
   doc="Replaces the privacy settings.",
   body="AccountPrivacy")

op("me.heartbeat", "POST", "me/heartbeat", client="Me", fn="Heartbeat",
   doc="Marks the account online for its friends. Throttled server-side, so calling often costs nothing extra.")

# ---------------------------------------------------------------------------------------------
# Operations: public keys
# ---------------------------------------------------------------------------------------------

op("me.getPublicKeys", "GET", "me/public-keys", client="Me", fn="GetPublicKeys",
   doc="Lists the account's public keys, revoked ones included.",
   returns=LIST("AccountPublicKey"))

op("me.addPublicKey", "POST", "me/public-keys", client="Me", fn="AddPublicKey",
   doc="Attaches a public key immediately (201). Needs an OAuth session (403 otherwise); 400 for unusable key material; 409 for a duplicate key or when the key limit is reached.",
   body="AccountPublicKeyRegistration", returns="AccountPublicKey")

op("me.revokePublicKey", "DELETE", "me/public-keys/{keyId}", client="Me", fn="RevokePublicKey",
   doc="Revokes one key and ends the sessions it started; idempotent. Needs an OAuth session (403 otherwise); 404 for an unknown key.",
   path_docs={"keyId": ("KeyId", "The key's id.")},
   returns="PublicKeyRevocation")

op("me.revokeAllPublicKeys", "DELETE", "me/public-keys/all", client="Me", fn="RevokeAllPublicKeys",
   doc="Revokes every active key and ends the sessions they started. Needs an OAuth session (403 otherwise).",
   returns="PublicKeyRevocation")

op("me.revokeCurrentPublicKey", "DELETE", "me/public-keys/current", client="Me", fn="RevokeCurrentPublicKey",
   doc="Revokes the key this session signed in with and ends its sessions. 409 no_public_key_session when the session did not use a key; 403 for a game's token.",
   returns="PublicKeyRevocation")

# ---------------------------------------------------------------------------------------------
# Operations: entitlements, achievements, activity
# ---------------------------------------------------------------------------------------------

op("entitlements.list", "GET", "me/entitlements", client="Entitlements", fn="List",
   doc="Lists the titles the signed-in account owns (unrevoked entitlements).",
   returns=LIST("AccountEntitlement"))

op("achievements.getMine", "GET", "me/achievements", client="Achievements", fn="GetMine",
   doc="Lists the achievements the signed-in account has unlocked, optionally for one title.",
   params=[q("titleId", GUID, "Only this title's achievements.")],
   returns=LIST("UnlockedAchievement"))

op("achievements.unlock", "POST", "me/achievements/unlock", client="Achievements", fn="Unlock",
   doc="Unlocks an achievement for the signed-in account. 400 when the achievement does not exist or the account lacks the title's entitlement.",
   body="AchievementUnlockRequest")

op("activity.getMyActivity", "GET", "me/activity", client="Activity", fn="GetMyActivity",
   doc="Reads the signed-in account's own activity feed (launches, external launches, downloads), newest first.",
   params=[q("since", TIME, "Only activity at or after this instant."),
           q("until", TIME, "Only activity before this instant."),
           q("limit", INT, "Maximum entries; the server caps it.")],
   returns=LIST("ActivityFeedItem"))
