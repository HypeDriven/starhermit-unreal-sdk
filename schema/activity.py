"""Activity (ActivityController) and linked external libraries (ExternalSoftwareController):
launch sessions, playtime and last-played, friends' playtime, a game's friend feed and
achievement page, friend and public activity feeds, external-library links and owned titles.
spec/catalog.html, spec/achievements.html."""
from dsl import *


# ---------------------------------------------------------------------------------------------
# Models
# ---------------------------------------------------------------------------------------------

model("ActivityPlaytime", "The caller's completed playtime in a catalog title.", [
    field("softwareTitleId", GUID, "The title."),
    field("totalMinutes", INT64, "Completed playtime in whole minutes."),
    field("totalSeconds", INT64, "Completed playtime in seconds."),
    field("lastPlayedAt", TIME, "When the caller last played it; unset when never.", opt=True),
])

model("ActivityExternalPlaytime", "The caller's completed playtime in an external game.", [
    field("provider", STR, "The provider, as sent."),
    field("externalId", STR, "The provider's id for the game, as sent."),
    field("totalMinutes", INT64, "Completed playtime in whole minutes."),
    field("totalSeconds", INT64, "Completed playtime in seconds."),
    field("lastPlayedAt", TIME, "When the caller last played it; unset when never.", opt=True),
])

model("ActivityFriendPlaytime", "One friend's playtime in a game.", [
    field("userId", GUID, "The friend."),
    field("username", STR, "The friend's display name."),
    field("minutes", INT64, "Completed playtime in minutes."),
    field("seconds", INT64, "Completed playtime in seconds."),
])

model("ActivityExternalLaunch", "A started external-game session.", [
    field("launchId", GUID, "The session id; end it with EndExternalLaunch."),
])

model("ActivityGameFeedItem", "One row of a game's friend feed.", [
    field("type", STR, "\"played\" (a completed session, with minutes) or \"rated\" (with stars)."),
    field("userId", GUID, "The friend."),
    field("username", STR, "The friend's display name."),
    field("timestamp", TIME, "When it happened."),
    field("minutes", INT64, "Session length in minutes, for \"played\"."),
    field("stars", INT, "Stars given, for \"rated\"."),
])

model("ActivityGameAchievement", "One achievement as a game's details page shows it to the caller.", [
    field("id", GUID, "Achievement id."),
    field("key", STR, "The achievement's key."),
    field("name", STR, "Display name."),
    field("description", STR, "Description."),
    field("icon", STR, "Icon URL.", opt=True),
    field("points", INT, "Points it is worth."),
    field("unlocked", BOOL, "Whether the caller has it."),
    field("unlockedAt", TIME, "When the caller unlocked it.", opt=True),
    field("friendsUnlocked", INT, "How many of the caller's friends have it."),
])

model("ActivityGameAchievements", "A game's achievements for its details page. Secret ones the caller has not unlocked are counted in hidden, not listed.", [
    field("total", INT, "Every achievement, secret ones included."),
    field("unlocked", INT, "How many the caller has unlocked."),
    field("hidden", INT, "Secret achievements left out of items."),
    field("items", LIST("ActivityGameAchievement"), "The visible achievements."),
])

model("ActivityEntry", "One activity feed entry.", [
    field("id", GUID, "Entry id."),
    field("userId", GUID, "Whose activity it is."),
    field("username", STR, "Their display name."),
    field("type", STR, "Activity type."),
    field("timestamp", TIME, "When it happened (UTC)."),
    field("softwareTitleId", GUID, "The catalog title involved, if any.", opt=True),
    field("titleName", STR, "The title's name, if any.", opt=True),
    field("metadata", STR, "Type-specific details as a JSON string, if any.", opt=True),
])

model("ExternalLibraryLink", "A linked external library account.", [
    field("provider", STR, "The provider."),
    field("externalUserId", STR, "The account's id at the provider."),
    field("createdAt", TIME, "When it was linked."),
])

model("ExternalOwnership", "A title the account owns on an external provider.", [
    field("id", GUID, "Ownership id; launch it with LaunchExternal."),
    field("provider", STR, "The provider."),
    field("externalSoftwareId", STR, "The provider's id for the title."),
    field("name", STR, "The title's name, when known.", opt=True),
    field("softwareTitleId", GUID, "The matching catalog title, when there is one.", opt=True),
])

model("ExternalLaunch", "How to launch an externally owned title.", [
    field("launchUri", STR, "The provider URI that launches it (e.g. steam://run/...)."),
])

request("ActivityStartExternalLaunchRequest", "Starts a session for a game with no catalog identity.", [
    field("provider", STR, "The provider (max 64 characters)."),
    field("externalSoftwareId", STR, "The provider's id for the game (max 256 characters)."),
    field("name", STR, "The game's name, shown in feeds (max 256 characters).", opt=True),
])

request("ExternalLibraryLinkRequest", "Links an external library account.", [
    field("provider", STR, "The provider."),
    field("externalUserId", STR, "The account's id at the provider."),
    field("accessToken", STR, "The provider access token."),
    field("refreshToken", STR, "The provider refresh token.", opt=True),
])

# ---------------------------------------------------------------------------------------------
# Operations
# ---------------------------------------------------------------------------------------------

TITLE = {"softwareTitleId": ("SoftwareTitleId", "The catalog title's id.")}
EXT = [q("provider", STR, "The provider.", opt=False),
       q("externalId", STR, "The provider's id for the game.", opt=False)]
FEED = [q("since", TIME, "Earliest activity to include."),
        q("until", TIME, "Latest activity to include."),
        q("limit", INT, "Most entries to return.")]

op("activity.endLaunch", "POST", "activity/launches/{id}/end", client="Activity", fn="EndLaunch",
   doc="Ends one of the caller's launch sessions now; 404 when it is not theirs.",
   path_docs={"id": ("LaunchId", "The launch session's id.")})

op("activity.getPlaytime", "GET", "activity/software/{softwareTitleId}/playtime", client="Activity", fn="GetPlaytime",
   doc="Reads the caller's completed playtime in a title and when they last played it.",
   path_docs=TITLE, returns="ActivityPlaytime")

op("activity.getFriendsPlaytime", "GET", "activity/software/{softwareTitleId}/friends-playtime", client="Activity", fn="GetFriendsPlaytime",
   doc="Lists the caller's friends who played a title most, by minutes descending (friends with none omitted).",
   path_docs=TITLE, params=[q("top", INT, "How many friends (server default 5).")],
   returns=LIST("ActivityFriendPlaytime"))

op("activity.startExternalLaunch", "POST", "activity/external-launches", client="Activity", fn="StartExternalLaunch",
   doc="Starts a session for a game with no catalog identity. 404 for an unknown shared game; 429 when it was launched under a minute ago.",
   body="ActivityStartExternalLaunchRequest", returns="ActivityExternalLaunch")

op("activity.endExternalLaunch", "POST", "activity/external-launches/{id}/end", client="Activity", fn="EndExternalLaunch",
   doc="Ends an external-game session now; 404 when it is not the caller's.",
   path_docs={"id": ("LaunchId", "The external launch's id.")})

op("activity.getExternalPlaytime", "GET", "activity/external/playtime", client="Activity", fn="GetExternalPlaytime",
   doc="Reads the caller's completed playtime in an external game and when they last played it.",
   params=EXT, returns="ActivityExternalPlaytime")

op("activity.getExternalFriendsPlaytime", "GET", "activity/external/friends-playtime", client="Activity", fn="GetExternalFriendsPlaytime",
   doc="Lists the caller's friends who played an external game most, by minutes descending.",
   params=EXT + [q("top", INT, "How many friends (server default 5).")],
   returns=LIST("ActivityFriendPlaytime"))

op("activity.getGameFeed", "GET", "activity/game-feed", client="Activity", fn="GetGameFeed",
   doc="Lists the caller's friends' recent sessions and ratings in one game, newest first.",
   params=[q("key", STR, "The game key: a catalog title guid or \"provider:externalId\".", opt=False),
           q("limit", INT, "Most rows (server default 20).")],
   returns=LIST("ActivityGameFeedItem"))

op("activity.getGameAchievements", "GET", "activity/achievements", client="Activity", fn="GetGameAchievements",
   doc="Reads one game's achievements for its details page: each visible one with whether the caller has it and how many friends do, plus totals.",
   params=[q("key", STR, "The game key: a catalog title guid or \"provider:externalId\".", opt=False)],
   returns="ActivityGameAchievements")

op("activity.getFriendActivity", "GET", "activity/friends", client="Activity", fn="GetFriendActivity",
   doc="Lists the caller's friends' recent activity.",
   params=FEED, returns=LIST("ActivityEntry"))

op("activity.getPublicActivity", "GET", "activity/public", client="Activity", fn="GetPublicActivity", cred="none",
   doc="Lists recent public activity. Anonymous.",
   params=FEED, returns=LIST("ActivityEntry"))

op("activity.getExternalLibraries", "GET", "me/external-libraries", client="Activity", fn="GetExternalLibraries",
   doc="Lists the caller's linked external library accounts.",
   returns=LIST("ExternalLibraryLink"))

op("activity.linkExternalLibrary", "POST", "me/external-libraries/link", client="Activity", fn="LinkExternalLibrary",
   doc="Links an external library account and synchronizes its titles. 400 when a token is too large.",
   body="ExternalLibraryLinkRequest")

op("activity.unlinkExternalLibrary", "DELETE", "me/external-libraries/{provider}", client="Activity", fn="UnlinkExternalLibrary",
   doc="Unlinks an external library provider.",
   path_docs={"provider": ("Provider", "The provider to unlink.")})

op("activity.getExternalSoftware", "GET", "me/external-software", client="Activity", fn="GetExternalSoftware",
   doc="Lists the titles the caller owns on external providers, by name.",
   params=[q("provider", STR, "Only this provider's titles."),
           q("page", INT, "Page number (default 1)."),
           q("pageSize", INT, "Items per page (default 20).")],
   returns=PAGE("ExternalOwnership"))

op("activity.launchExternal", "POST", "external-software/{ownershipId}/launch", client="Activity", fn="LaunchExternal",
   doc="Records a launch of an externally owned title and returns the URI that starts it; 404 when not owned or not launchable.",
   path_docs={"ownershipId": ("OwnershipId", "The ownership's id.")},
   returns="ExternalLaunch")
