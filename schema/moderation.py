"""Content moderation (GameModerationController, spec/moderation.html and spec/content-moderation.html).

Player and game-server routes sit under games/{slug}/moderation on the Game client, where a full
session or the game's launch token reaches them. Owner routes sit under
me/github-games/{id}/moderation on BrowserGames, where no scoped token can go.

Check and flag read their JSON body through a per-game cap (413 too_large past it); errors carry
{error, code, retryAfterSeconds} and a Retry-After header on 429/503."""
from dsl import *


GAME_ID = {"id": ("GameId", "The hosted game's id.")}

# ---- Shared ----------------------------------------------------------------------------------

model("ModerationCategory", "One category a classifier found, with how severe it is.", [
    field("category", STR, "The category, e.g. harassment."),
    field("severity", STR, "How severe the finding is."),
])

model("ModerationThreshold", "The severities (1-3) at which a category is held for review and blocked.", [
    field("review", INT, "Severity from which content is held for review."),
    field("block", INT, "Severity from which content is blocked; no lower than review."),
], write=True)

# ---- Discovery -------------------------------------------------------------------------------

model("ModerationDiscovery", "What moderation a game offers right now, and its limits.", [
    field("checksAvailable", BOOL, "Whether checks can be made."),
    field("contentReportingAvailable", BOOL, "Whether content can be flagged with evidence."),
    field("disabledReason", STR, "Why checks are off: moderation_not_configured or game_budget_disabled.", opt=True),
    field("policyVersion", STR, "The effective policy version decisions are made under."),
    field("supportedKinds", LIST(STR), "Content kinds accepted: text, image."),
    field("supportedContexts", LIST(STR), "Contexts accepted: chat, name, generated-content, user-content."),
    field("limits", MAP(INT64), "The game's moderation limits (and the caller's own, where per-player), by limit key."),
    field("acceptedPreviousPolicyVersion", STR, "A previous policy version still honoured, if any.", opt=True),
    field("previousPolicyValidUntil", TIME, "Until when that previous version is honoured.", opt=True),
    field("deliveredContentGraceSeconds", INT, "Grace for content already delivered under an older policy, in seconds."),
])

# ---- Checks ----------------------------------------------------------------------------------

request("ModerationCheckItemInput", "One item to check: text (text set) or an image (contentType and dataBase64 set).", [
    field("id", STR, "The caller's id for the item, unique in the batch, at most 128 characters."),
    field("kind", STR, "text or image."),
    field("context", STR, "Where it will appear: chat, name, generated-content or user-content."),
    field("text", STR, "The text, for a text item.", opt=True),
    field("contentType", STR, "image/png, image/jpeg or image/webp, for an image item.", opt=True),
    field("dataBase64", STR, "The image bytes as strict padded base64, for an image item.", opt=True),
])

request("ModerationCheckInput", "A batch of content to check.", [
    field("items", LIST("ModerationCheckItemInput"), "The items to check."),
    field("sessionId", GUID, "The game session the content belongs to; a game server names it.", opt=True),
    field("participantUserId", GUID, "The player a game server checks on behalf of.", opt=True),
    field("attribution", STR, "player (default) or game; game is a server-only recheck attributed to the game.", opt=True),
])

model("ModerationItem", "One checked item and its decision. Nothing is shareable until its decision is allow.", [
    field("id", STR, "The caller's item id."),
    field("contentHash", STR, "sha256:<hex> of the bytes the platform received."),
    field("status", STR, "pending, complete or failed."),
    field("code", STR, "Why an item failed, e.g. moderation_unavailable.", opt=True),
    field("decision", STR, "allow, review or block, once complete.", opt=True),
    field("categories", LIST("ModerationCategory"), "What the classifier found.", opt=True),
    field("revision", INT, "The decision's revision.", opt=True),
    field("checkedAt", TIME, "When the decision was made.", opt=True),
    field("validUntil", TIME, "Until when an allow may be relied on.", opt=True),
    field("decisionPolicyVersion", STR, "The policy version the decision was made under.", opt=True),
])

model("ModerationCheck", "The answer to a check, finished or still pending.", [
    field("checkId", GUID, "Set only while some item is pending: the check to poll.", opt=True),
    field("policyVersion", STR, "The effective policy version."),
    field("items", LIST("ModerationItem"), "The items, in the order sent."),
    field("pollAfterSeconds", INT, "How long to wait before polling a pending check.", opt=True),
    field("expiresAt", TIME, "When a pending check's result stops being kept.", opt=True),
])

op("moderation.getDiscovery", "GET", "games/{slug}/moderation", client="Game", fn="GetModerationDiscovery", cred="client",
   doc="Reads whether moderation is available for this game, its policy version, the kinds and contexts it accepts and its limits. 429 with Retry-After past the read rate.",
   returns="ModerationDiscovery")

op("moderation.check", "POST", "games/{slug}/moderation/check", client="Game", fn="CheckModeration", cred="client",
   doc="Checks a batch of text and images. Answers 200 when every item has a decision, or 202 with Retry-After and a checkId to poll with GetModerationCheck when some are pending; 413 too_large past the game's cap, 429 with Retry-After past a rate or budget, 503 overloaded/moderation_unavailable with Retry-After.",
   body="ModerationCheckInput", returns="ModerationCheck")

op("moderation.getCheck", "GET", "games/{slug}/moderation/checks/{checkId}", client="Game", fn="GetModerationCheck", cred="client",
   doc="Polls a check that answered 202; still pending items carry status pending (with Retry-After). 410 check_expired once a finished check's result is no longer kept.",
   path_docs={"checkId": ("CheckId", "The checkId from a 202 answer.")},
   returns="ModerationCheck")

# ---- Lookup ----------------------------------------------------------------------------------

request("ModerationLookupInput", "Content hashes to look decisions up for.", [
    field("hashes", LIST(STR), "sha256:<64 lowercase hex> hashes."),
    field("kind", STR, "text or image.", opt=True),
    field("context", STR, "The context the content appears in.", opt=True),
    field("contentType", STR, "For images: image/png, image/jpeg or image/webp.", opt=True),
])

model("ModerationLookupItem", "The decision held for one hash, if any. An unknown hash is not shareable.", [
    field("contentHash", STR, "The hash looked up."),
    field("status", STR, "Whether a decision is held for it."),
    field("reason", STR, "Why there is no usable decision.", opt=True),
    field("decision", STR, "allow, review or block.", opt=True),
    field("categories", LIST("ModerationCategory"), "What the classifier found.", opt=True),
    field("revision", INT, "The decision's revision.", opt=True),
    field("checkedAt", TIME, "When the decision was made.", opt=True),
    field("validUntil", TIME, "Until when an allow may be relied on.", opt=True),
    field("decisionPolicyVersion", STR, "The policy version the decision was made under.", opt=True),
])

model("ModerationLookup", "Decisions for a set of hashes.", [
    field("policyVersion", STR, "The effective policy version."),
    field("items", LIST("ModerationLookupItem"), "One entry per hash."),
])

op("moderation.lookup", "POST", "games/{slug}/moderation/decisions/lookup", client="Game", fn="LookupModerationDecisions", cred="client",
   doc="Looks up decisions already made for content hashes, without sending the content. 400 invalid_hash for a malformed hash.",
   body="ModerationLookupInput", returns="ModerationLookup")

# ---- Flags -----------------------------------------------------------------------------------

request("ModerationFlagInput", "A flag on content, a player, or both.", [
    field("contentHash", STR, "The hash of the flagged content; must match content.", opt=True),
    field("targetUserId", GUID, "The player flagged; needs the sessionId you shared.", opt=True),
    field("sessionId", GUID, "The game session the flag concerns.", opt=True),
    field("reason", STR, "Why, at most 64 characters."),
    field("note", STR, "Free text for the reviewer.", opt=True),
    field("content", "ModerationCheckItemInput", "The flagged content itself, as evidence.", opt=True),
])

model("ModerationFlagReceipt", "The flag just filed.", [
    field("flagId", GUID, "The flag's id."),
    field("status", STR, "Its status."),
    field("createdAt", TIME, "When it was filed."),
])

op("moderation.flag", "POST", "games/{slug}/moderation/flags", client="Game", fn="FlagContent", cred="client",
   doc="Flags content or another player (players only; a game server gets 403). Answers 201; 413 too_large past the game's cap, 429 flag_rate_limited/flag_queue_full with Retry-After.",
   body="ModerationFlagInput", returns="ModerationFlagReceipt")

# ---- Takedown feed ---------------------------------------------------------------------------

model("ModerationRemovedItem", "Content made unshareable.", [
    field("contentHash", STR, "The content's hash."),
    field("kind", STR, "text or image."),
    field("contentType", STR, "Its media type."),
    field("context", STR, "Where it appeared."),
    field("scope", STR, "What the removal covers."),
    field("decision", STR, "The decision now in force."),
    field("revision", INT, "The decision's revision."),
    field("policyVersion", STR, "The policy version it was decided under."),
    field("removedAt", TIME, "When it was removed."),
    field("reason", STR, "Why."),
])

model("ModerationRemoved", "One page of the takedown feed.", [
    field("items", LIST("ModerationRemovedItem"), "Removals since the cursor, oldest first."),
    field("nextCursor", STR, "The cursor to pass as since next time."),
    field("hasMore", BOOL, "Whether more removals follow right away."),
    field("policyVersion", STR, "The effective policy version."),
])

op("moderation.getRemoved", "GET", "games/{slug}/moderation/removed", client="Game", fn="GetModerationRemoved", cred="client",
   doc="Reads the game's takedown feed: content made unshareable since a cursor. 410 cursor_expired when the cursor is older than the feed keeps.",
   params=[q("since", STR, "A nextCursor from an earlier page; omit to start from the oldest kept."),
           q("pageSize", INT, "Items per page (default 100).")],
   returns="ModerationRemoved")

# ---- Owner: policy ---------------------------------------------------------------------------

model("ModerationPolicy", "A game's moderation policy on top of the platform baseline.", [
    field("audienceRating", STR, "everyone, teen or mature."),
    field("categoryThresholds", MAP("ModerationThreshold"), "The game's own thresholds by category."),
    field("effectiveThresholds", MAP("ModerationThreshold"), "Baseline and game policy combined."),
    field("version", INT, "The game policy's own version (0 when none); what expectedVersion is compared with."),
    field("policyVersion", STR, "The effective version decisions are made under."),
])

request("ModerationPolicyInput", "A new policy; it may only be stricter than the baseline.", [
    field("audienceRating", STR, "everyone, teen or mature.", opt=True),
    field("categoryThresholds", MAP("ModerationThreshold"), "Thresholds by category.", opt=True),
    field("expectedVersion", INT, "The version read; 409 policy_version_conflict when it changed.", opt=True),
])

op("moderationOwner.getPolicy", "GET", "me/github-games/{id}/moderation/policy", client="BrowserGames", fn="GetModerationPolicy",
   doc="Reads the owner's moderation policy for a hosted game.", path_docs=GAME_ID, returns="ModerationPolicy")

op("moderationOwner.setPolicy", "PUT", "me/github-games/{id}/moderation/policy", client="BrowserGames", fn="SetModerationPolicy",
   doc="Replaces the game's moderation policy. 400 invalid_policy, 403 when weaker than the baseline, 409 policy_version_conflict, 429 past the owner write rate.",
   path_docs=GAME_ID, body="ModerationPolicyInput", returns="ModerationPolicy")

# ---- Owner: flags ----------------------------------------------------------------------------

model("ModerationFlag", "A flag a player filed, as the owner sees it.", [
    field("id", GUID, "The flag's id."),
    field("status", STR, "open, upheld or dismissed."),
    field("revision", INT, "What expectedRevision is compared with."),
    field("reason", STR, "The reporter's reason."),
    field("note", STR, "The reporter's note."),
    field("reporterUserId", GUID, "Who filed it."),
    field("targetUserId", GUID, "The player flagged.", opt=True),
    field("sessionId", GUID, "The session concerned.", opt=True),
    field("contentHash", STR, "The flagged content's hash.", opt=True),
    field("kind", STR, "The flagged content's kind.", opt=True),
    field("contentType", STR, "The flagged content's media type.", opt=True),
    field("context", STR, "Where it appeared.", opt=True),
    field("evidenceBytes", INT64, "Size of the evidence kept."),
    field("triageNote", STR, "The owner's triage note.", opt=True),
    field("createdAt", TIME, "When it was filed."),
    field("updatedAt", TIME, "When it last changed."),
    field("expiresAt", TIME, "When it and its evidence stop being kept."),
])

request("ModerationTriageInput", "An owner's decision on a flag (uphold/dismiss) or a held review (allow/block).", [
    field("action", STR, "uphold or dismiss for a flag; allow or block for a review."),
    field("note", STR, "A note, at most 2000 characters.", opt=True),
    field("expectedRevision", INT, "The revision read; 409 revision_conflict when it changed.", opt=True),
])

op("moderationOwner.getFlags", "GET", "me/github-games/{id}/moderation/flags", client="BrowserGames", fn="ListModerationFlags",
   doc="Lists the flags players filed for a hosted game, one page at a time.", path_docs=GAME_ID,
   params=[q("status", STR, "open, upheld or dismissed."), q("page", INT, "1-based page (default 1)."),
           q("pageSize", INT, "Items per page (default 20).")],
   returns=PAGE("ModerationFlag"))

op("moderationOwner.getFlag", "GET", "me/github-games/{id}/moderation/flags/{flagId}", client="BrowserGames", fn="GetModerationFlag",
   doc="Reads one flag.", path_docs={**GAME_ID, "flagId": ("FlagId", "The flag's id.")}, returns="ModerationFlag")

op("moderationOwner.getFlagEvidence", "GET", "me/github-games/{id}/moderation/flags/{flagId}/evidence", client="BrowserGames",
   fn="GetModerationFlagEvidence",
   doc="Downloads a flag's evidence as bytes (served as an attachment; never render it unsandboxed). 404 when the flag carries no content, 410 evidence_expired.",
   path_docs={**GAME_ID, "flagId": ("FlagId", "The flag's id.")}, returns=BYTES)

op("moderationOwner.triageFlag", "PATCH", "me/github-games/{id}/moderation/flags/{flagId}", client="BrowserGames", fn="TriageModerationFlag",
   doc="Upholds or dismisses a flag; upholding flagged content takes it down. 409 revision_conflict, 429 past the owner write rate.",
   path_docs={**GAME_ID, "flagId": ("FlagId", "The flag's id.")}, body="ModerationTriageInput", returns="ModerationFlag")

# ---- Owner: reviews --------------------------------------------------------------------------

model("ModerationReview", "Content held for the owner's review.", [
    field("id", GUID, "The review's id."),
    field("status", STR, "open, allowed, blocked or expired."),
    field("revision", INT, "The decision's revision; what expectedRevision is compared with."),
    field("decision", STR, "The decision in force."),
    field("contentHash", STR, "The content's hash."),
    field("kind", STR, "text or image."),
    field("contentType", STR, "Its media type."),
    field("context", STR, "Where it appeared."),
    field("categories", LIST("ModerationCategory"), "What the classifier found."),
    field("ownerMayAllow", BOOL, "False when the platform baseline alone holds it: not the game's call."),
    field("contentAvailable", BOOL, "Whether the held content can still be downloaded."),
    field("note", STR, "The owner's note.", opt=True),
    field("createdAt", TIME, "When it was held."),
    field("updatedAt", TIME, "When it last changed."),
    field("expiresAt", TIME, "When the held content stops being kept."),
])

op("moderationOwner.getReviews", "GET", "me/github-games/{id}/moderation/reviews", client="BrowserGames", fn="ListModerationReviews",
   doc="Lists content held for review for a hosted game, one page at a time.", path_docs=GAME_ID,
   params=[q("status", STR, "open, allowed, blocked or expired."), q("page", INT, "1-based page (default 1)."),
           q("pageSize", INT, "Items per page (default 20).")],
   returns=PAGE("ModerationReview"))

op("moderationOwner.getReview", "GET", "me/github-games/{id}/moderation/reviews/{reviewId}", client="BrowserGames", fn="GetModerationReview",
   doc="Reads one held review.", path_docs={**GAME_ID, "reviewId": ("ReviewId", "The review's id.")}, returns="ModerationReview")

op("moderationOwner.getReviewContent", "GET", "me/github-games/{id}/moderation/reviews/{reviewId}/content", client="BrowserGames",
   fn="GetModerationReviewContent",
   doc="Downloads the held content as bytes (served as an attachment; never render it unsandboxed). 410 review_expired once it is no longer kept.",
   path_docs={**GAME_ID, "reviewId": ("ReviewId", "The review's id.")}, returns=BYTES)

op("moderationOwner.decideReview", "PATCH", "me/github-games/{id}/moderation/reviews/{reviewId}", client="BrowserGames", fn="DecideModerationReview",
   doc="Allows or blocks held content. 403 baseline_review_required when the baseline holds it, 409 revision_conflict/not_reviewable/policy_changed, 410 review_expired, 429 past the owner write rate.",
   path_docs={**GAME_ID, "reviewId": ("ReviewId", "The review's id.")}, body="ModerationTriageInput", returns="ModerationReview")
