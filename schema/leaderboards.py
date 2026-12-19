"""Leaderboard definitions, ranked entries and the retired client score submission (LeaderboardsController,
spec/achievements.html). Publisher-side definition management is in publishing.py."""
from dsl import *


LEADERBOARD_ID = {"id": ("LeaderboardId", "The leaderboard's id.")}

model("LeaderboardDefinition", "A leaderboard's definition.", [
    field("id", GUID, "The leaderboard's id."),
    field("softwareTitleId", GUID, "The catalog title it belongs to, if any.", opt=True),
    field("gameDefinitionId", GUID, "The game that owns it, for a game-owned board.", opt=True),
    field("key", STR, "The key a game's server logic submits under; empty for catalog boards.", opt=True),
    field("name", STR, "Display name."),
    field("scoreType", STR, "Score type, e.g. integer, float or time-ms."),
    field("sortDirection", STR, "Sort direction (asc or desc)."),
    field("resetSchedule", STR, "Reset schedule; empty for a board that never resets.", opt=True),
    field("currentPeriodStartedAt", TIME, "When the current period began; unset when it never resets.", opt=True),
    field("nextResetAt", TIME, "When it next starts over; unset when it never resets.", opt=True),
    field("minScore", DOUBLE, "Lowest accepted score.", opt=True),
    field("maxScore", DOUBLE, "Highest accepted score.", opt=True),
    field("scope", STR, "Scope label."),
    field("region", STR, "Region.", opt=True),
    field("isActive", BOOL, "Whether it accepts scores."),
    field("createdAt", TIME, "When it was created."),
    field("updatedAt", TIME, "When it was last changed."),
])

model("LeaderboardEntry", "One ranked entry; the rank is assigned by the server.", [
    field("id", GUID, "The entry's id."),
    field("userId", GUID, "The player."),
    field("username", STR, "The player's username; show displayName instead."),
    field("displayName", STR, "The name to show: nickname, else username."),
    field("score", DOUBLE, "The score."),
    field("rank", INT, "Server-assigned rank."),
    field("region", STR, "Region.", opt=True),
    field("submittedAt", TIME, "When it was submitted."),
])

request("LeaderboardScoreSubmission", "A score to submit.", [
    field("score", DOUBLE, "The score."),
])

op("leaderboards.list", "GET", "leaderboards", client="Leaderboards", fn="List", cred="none",
   doc="Lists leaderboard definitions by name, optionally filtered. Anonymous.",
   params=[q("scope", STR, "Only boards with this scope."),
           q("region", STR, "Only boards for this region."),
           q("titleId", GUID, "Only boards of this catalog title.")],
   returns=LIST("LeaderboardDefinition"))

op("leaderboards.get", "GET", "leaderboards/{id}", client="Leaderboards", fn="Get", cred="none",
   doc="Reads one leaderboard definition. Anonymous; 404 when it does not exist.",
   path_docs=LEADERBOARD_ID, returns="LeaderboardDefinition")

op("leaderboards.getEntries", "GET", "leaderboards/{id}/entries", client="Leaderboards", fn="GetEntries", cred="optional",
   doc="Reads a page of ranked entries in the current period. Anonymous unless friendsOnly is set, which needs a session (401 otherwise).",
   path_docs=LEADERBOARD_ID,
   params=[q("scope", STR, "Scope filter."),
           q("region", STR, "Only entries from this region."),
           q("friendsOnly", BOOL, "Only the caller and their friends."),
           q("page", INT, "1-based page number (default 1)."),
           q("pageSize", INT, "Items per page (default 20, at most 100).")],
   returns=PAGE("LeaderboardEntry"))

op("leaderboards.submitScore", "POST", "leaderboards/{id}/submit", client="Leaderboards", fn="SubmitScore",
   doc="Retired by the platform: always fails with 410 client_scores_retired. Scores are written only by a game's server logic. Kept so existing code compiles.",
   path_docs=LEADERBOARD_ID, body="LeaderboardScoreSubmission", returns="LeaderboardEntry")
