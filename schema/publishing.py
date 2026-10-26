"""Publisher accounts (PublisherController), their achievement and leaderboard definitions
(PublisherAchievementsController, PublisherLeaderboardsController) and entitlement grants
(PublisherEntitlementsController). spec/publishers.html. All need the
publisher.content.manage permission (members: publisher.members.manage; builds additionally
publisher.binary.publish)."""
from dsl import *


PUBLISHER_ID = ("PublisherId", "The publisher's id.")

model("Publisher", "A publisher account.", [
    field("id", GUID, "The publisher's id."),
    field("name", STR, "Name."),
    field("description", STR, "Description."),
    field("ownerUserId", GUID, "The owning account."),
    field("createdAt", TIME, "When it was created."),
    field("updatedAt", TIME, "When it was last changed."),
])

model("PublisherMember", "A publisher membership.", [
    field("id", GUID, "The membership's id."),
    field("publisherId", GUID, "The publisher."),
    field("userId", GUID, "The member's account."),
    field("role", STR, "Role, e.g. Owner or Member."),
    field("joinedAt", TIME, "When they joined."),
])

request("PublisherCreate", "A new publisher.", [
    field("name", STR, "Name."),
    field("description", STR, "Description."),
])

request("PublisherMemberAdd", "The account to add to a publisher.", [
    field("userId", GUID, "The account to add."),
])

request("PublisherTitleSave", "Title metadata to create or update. Nested entities and server-managed fields are not accepted.", [
    field("id", GUID, "The title to update; unset creates a new one.", opt=True),
    field("publisherId", GUID, "The owning publisher (cannot be changed on update)."),
    field("name", STR, "Name."),
    field("description", STR, "Description."),
    field("category", STR, "Category."),
    field("platform", STR, "Platform."),
    field("releaseStatus", STR, "Release status."),
    field("tags", LIST(STR), "Tags."),
    field("priceCents", INT, "List price in US cents (taken at creation)."),
])

request("PublisherUploadRequest", "The title to upload a build of.", [
    field("titleId", GUID, "The catalog title."),
])

model("PublisherUploadTarget", "A pre-signed upload slot for one asset of a new build.", [
    field("type", STR, "Asset type: executable, data or metadata."),
    field("uploadUrl", STR, "Pre-signed URL to upload the asset to."),
    field("fieldKey", STR, "Storage key to pass back when finalizing."),
])

request("PublisherBuildAsset", "One uploaded asset of a build.", [
    field("type", STR, "Asset type, as the upload target named it."),
    field("checksum", STR, "Checksum of the uploaded bytes."),
    field("fieldKey", STR, "The upload target's storage key."),
])

request("PublisherBuildFinalize", "Registers an uploaded build.", [
    field("titleId", GUID, "The catalog title."),
    field("buildId", GUID, "The build to update; unset creates one.", opt=True),
    field("version", STR, "Version string."),
    field("releaseNotes", STR, "Release notes."),
    field("assets", LIST("PublisherBuildAsset"), "The uploaded assets."),
])

request("PublisherEntitlementChange", "An entitlement to grant or revoke.", [
    field("userId", GUID, "The recipient account."),
    field("softwareTitleId", GUID, "The catalog title."),
])

model("AchievementDefinition", "An achievement definition as stored.", [
    field("id", GUID, "The achievement's id."),
    field("softwareTitleId", GUID, "The catalog title that owns it, if any.", opt=True),
    field("gameDefinitionId", GUID, "The scripted game that owns it, if any.", opt=True),
    field("origin", STR, "For a game-scoped achievement: Declared (by the script) or Owner."),
    field("key", STR, "Stable key."),
    field("name", STR, "Display name."),
    field("description", STR, "Description."),
    field("icon", STR, "Icon URL.", opt=True),
    field("secret", BOOL, "Whether it is hidden until unlocked."),
    field("points", INT, "Points it is worth."),
    field("visibility", STR, "Visibility label.", opt=True),
    field("criteria", STR, "Unlock criteria text.", opt=True),
    field("createdAt", TIME, "When it was created."),
    field("updatedAt", TIME, "When it was last changed."),
])

request("AchievementDefinitionCreate", "A new achievement definition.", [
    field("key", STR, "Stable key (required)."),
    field("name", STR, "Display name (required)."),
    field("description", STR, "Description (required)."),
    field("icon", STR, "Icon URL.", opt=True),
    field("secret", BOOL, "Whether it is hidden until unlocked."),
    field("points", INT, "Points it is worth."),
    field("visibility", STR, "Visibility label.", opt=True),
    field("criteria", STR, "Unlock criteria text.", opt=True),
])

request("AchievementDefinitionUpdate", "Changes to an achievement definition; unset members are left as they are.", [
    field("key", STR, "Stable key.", opt=True),
    field("name", STR, "Display name.", opt=True),
    field("description", STR, "Description.", opt=True),
    field("icon", STR, "Icon URL.", opt=True),
    field("secret", BOOL, "Whether it is hidden until unlocked.", opt=True),
    field("points", INT, "Points it is worth.", opt=True),
    field("visibility", STR, "Visibility label.", opt=True),
    field("criteria", STR, "Unlock criteria text.", opt=True),
])

request("LeaderboardDefinitionCreate", "A new leaderboard definition.", [
    field("name", STR, "Display name."),
    field("scoreType", STR, "Score type, e.g. integer, float or time-ms."),
    field("sortDirection", STR, "Sort direction (asc or desc)."),
    field("resetSchedule", STR, "Reset schedule; unset never resets.", opt=True),
    field("minScore", DOUBLE, "Lowest accepted score.", opt=True),
    field("maxScore", DOUBLE, "Highest accepted score.", opt=True),
    field("scope", STR, "Scope label."),
    field("region", STR, "Region.", opt=True),
    field("isActive", BOOL, "Whether it accepts scores."),
    field("softwareTitleId", GUID, "The catalog title it belongs to; the caller must manage it.", opt=True),
])

request("LeaderboardDefinitionUpdate", "Changes to a leaderboard definition; unset members are left as they are.", [
    field("name", STR, "Display name.", opt=True),
    field("scoreType", STR, "Score type.", opt=True),
    field("sortDirection", STR, "Sort direction.", opt=True),
    field("resetSchedule", STR, "Reset schedule.", opt=True),
    field("minScore", DOUBLE, "Lowest accepted score.", opt=True),
    field("maxScore", DOUBLE, "Highest accepted score.", opt=True),
    field("scope", STR, "Scope label.", opt=True),
    field("region", STR, "Region.", opt=True),
    field("isActive", BOOL, "Whether it accepts scores.", opt=True),
    field("softwareTitleId", GUID, "Move it to this catalog title (the caller must manage both).", opt=True),
])

# ---------------------------------------------------------------------------------------------
# Publishers, members, titles, builds, analytics
# ---------------------------------------------------------------------------------------------

op("publishers.create", "POST", "publisher", client="Publishers", fn="Create",
   doc="Creates a publisher owned by the caller. Answers 201 with no body; read it back with GetMine.",
   body="PublisherCreate")

op("publishers.getMine", "GET", "publisher", client="Publishers", fn="GetMine",
   doc="Lists the publishers the caller is a member of.",
   returns=LIST("Publisher"))

op("publishers.addMember", "POST", "publisher/{publisherId}/members", client="Publishers", fn="AddMember",
   doc="Adds an account to a publisher. Owner only; needs publisher.members.manage.",
   path_docs={"publisherId": PUBLISHER_ID}, body="PublisherMemberAdd")

op("publishers.removeMember", "DELETE", "publisher/{publisherId}/members/{memberUserId}", client="Publishers", fn="RemoveMember",
   doc="Removes an account from a publisher. Owner only; needs publisher.members.manage.",
   path_docs={"publisherId": PUBLISHER_ID, "memberUserId": ("MemberUserId", "The member's account id.")})

op("publishers.getMember", "GET", "publisher/{publisherId}/members/{memberUserId}", client="Publishers", fn="GetMember",
   doc="Reads one membership. 404 both when the account is not a member and when the caller is outside the publisher.",
   path_docs={"publisherId": PUBLISHER_ID, "memberUserId": ("MemberUserId", "The member's account id.")},
   returns="PublisherMember")

op("publishers.createOrUpdateTitle", "POST", "publisher/software", client="Publishers", fn="CreateOrUpdateTitle",
   doc="Creates a catalog title, or updates one the caller's publisher owns, and returns it (201). 403 when the caller is not a member of the owning publisher.",
   body="PublisherTitleSave", returns="SoftwareTitle")

op("publishers.generateUploadTargets", "POST", "publisher/software/upload", client="Publishers", fn="GenerateUploadTargets",
   doc="Issues pre-signed upload slots for a new build's assets. Needs publisher.binary.publish as well as membership of the owning publisher (403 otherwise).",
   body="PublisherUploadRequest", returns=LIST("PublisherUploadTarget"))

op("publishers.finalizeBuild", "POST", "publisher/software/build/finalize", client="Publishers", fn="FinalizeBuild",
   doc="Registers an uploaded build and its assets. Needs publisher.binary.publish as well as membership of the owning publisher (403 otherwise).",
   body="PublisherBuildFinalize")

op("publishers.getDownloadAnalytics", "GET", "publisher/analytics/downloads", client="Publishers", fn="GetDownloadAnalytics",
   doc="Counts downloads per title of a publisher, keyed by title id. Members only.",
   params=[q("publisherId", GUID, "The publisher.", opt=False)],
   returns=MAP(INT))

op("publishers.getLaunchAnalytics", "GET", "publisher/analytics/launches", client="Publishers", fn="GetLaunchAnalytics",
   doc="Counts launches per title of a publisher, keyed by title id. Members only.",
   params=[q("publisherId", GUID, "The publisher.", opt=False)],
   returns=MAP(INT))

# ---------------------------------------------------------------------------------------------
# Entitlements
# ---------------------------------------------------------------------------------------------

op("publishers.grantEntitlement", "POST", "publisher/entitlements/grant", client="Publishers", fn="GrantEntitlement",
   doc="Grants an account an entitlement to one of the caller's publisher's titles. 403 when not a member of the title's publisher, 404 for an unknown title or recipient.",
   body="PublisherEntitlementChange")

op("publishers.revokeEntitlement", "POST", "publisher/entitlements/revoke", client="Publishers", fn="RevokeEntitlement",
   doc="Revokes an account's active entitlement to one of the caller's publisher's titles. 403 when not a member of the title's publisher, 404 for an unknown title or recipient.",
   body="PublisherEntitlementChange")

# ---------------------------------------------------------------------------------------------
# Achievement definitions
# ---------------------------------------------------------------------------------------------

ACHIEVEMENT_ID = {"id": ("AchievementId", "The achievement definition's id.")}

op("publishers.createAchievement", "POST", "publisher/titles/{titleId}/achievements", client="Publishers", fn="CreateAchievement",
   doc="Defines an achievement for a title the caller's publisher owns and returns it (201). 400 without key, name and description; 403 when not a member.",
   path_docs={"titleId": ("TitleId", "The catalog title's id.")},
   body="AchievementDefinitionCreate", returns="AchievementDefinition")

op("publishers.listAchievements", "GET", "publisher/titles/{titleId}/achievements", client="Publishers", fn="ListAchievements",
   doc="Lists a title's achievement definitions as players see them (secret ones are omitted).",
   path_docs={"titleId": ("TitleId", "The catalog title's id.")},
   returns=LIST("TitleAchievement"))

op("publishers.getAchievement", "GET", "publisher/achievements/{id}", client="Publishers", fn="GetAchievement",
   doc="Reads one achievement definition. 404 when it does not exist.",
   path_docs=ACHIEVEMENT_ID, returns="AchievementDefinition")

op("publishers.updateAchievement", "PUT", "publisher/achievements/{id}", client="Publishers", fn="UpdateAchievement",
   doc="Changes the members that are set and returns the definition. 403 when not a member of the owning publisher, 404 when it does not exist.",
   path_docs=ACHIEVEMENT_ID, body="AchievementDefinitionUpdate", returns="AchievementDefinition")

op("publishers.deleteAchievement", "DELETE", "publisher/achievements/{id}", client="Publishers", fn="DeleteAchievement",
   doc="Deletes an achievement definition. 403 when not a member of the owning publisher, 404 when it does not exist.",
   path_docs=ACHIEVEMENT_ID)

# ---------------------------------------------------------------------------------------------
# Leaderboard definitions
# ---------------------------------------------------------------------------------------------

LEADERBOARD_ID = {"id": ("LeaderboardId", "The leaderboard's id.")}

op("publishers.createLeaderboard", "POST", "publisher/leaderboards", client="Publishers", fn="CreateLeaderboard",
   doc="Defines a leaderboard for a title the caller's publisher owns and returns it (201). 400 for invalid values, 403 when not a member.",
   body="LeaderboardDefinitionCreate", returns="LeaderboardDefinition")

op("publishers.getLeaderboard", "GET", "publisher/leaderboards/{id}", client="Publishers", fn="GetLeaderboard",
   doc="Reads one leaderboard definition. 404 when it does not exist.",
   path_docs=LEADERBOARD_ID, returns="LeaderboardDefinition")

op("publishers.updateLeaderboard", "PUT", "publisher/leaderboards/{id}", client="Publishers", fn="UpdateLeaderboard",
   doc="Changes the members that are set and returns the definition. 400 for invalid values, 403 when not a member of the owning publisher (or of the target title's), 404 when it does not exist.",
   path_docs=LEADERBOARD_ID, body="LeaderboardDefinitionUpdate", returns="LeaderboardDefinition")

op("publishers.deleteLeaderboard", "DELETE", "publisher/leaderboards/{id}", client="Publishers", fn="DeleteLeaderboard",
   doc="Deletes a leaderboard definition. 403 when not a member of the owning publisher, 404 when it does not exist.",
   path_docs=LEADERBOARD_ID)
