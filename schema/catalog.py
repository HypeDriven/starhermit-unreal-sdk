"""The software catalog (SoftwareController, SoftwareDownloadController), a title's achievement
definitions (SoftwareAchievementsController), ratings (RatingsController) and the wishlist
(WishlistController). spec/catalog.html, spec/achievements.html."""
from dsl import *


TITLE_ID = {"id": ("TitleId", "The catalog title's id.")}

# ---------------------------------------------------------------------------------------------
# Software
# ---------------------------------------------------------------------------------------------

model("SoftwareTitle", "A catalog title (title metadata only; builds are read separately).", [
    field("id", GUID, "The title's id."),
    field("name", STR, "Display name."),
    field("description", STR, "Description."),
    field("publisherId", GUID, "The publisher that owns the title."),
    field("category", STR, "Category."),
    field("platform", STR, "Platform."),
    field("releaseStatus", STR, "Release status."),
    field("tags", LIST(STR), "Tags."),
    field("priceCents", INT, "List price in US cents; 0 means free and self-claimable."),
    field("createdAt", TIME, "When the title was created."),
    field("updatedAt", TIME, "When the title was last changed."),
])

model("SoftwareBuild", "One build of a catalog title.", [
    field("id", GUID, "The build's id."),
    field("titleId", GUID, "The title it belongs to."),
    field("version", STR, "Version string."),
    field("releaseDate", TIME, "Release date."),
    field("releaseNotes", STR, "Release notes."),
    field("metadata", STR, "Free-form metadata the publisher stored, as text.", opt=True),
    field("createdAt", TIME, "When the build was created."),
    field("updatedAt", TIME, "When the build was last changed."),
])

model("SoftwareLaunchSession", "A launch session opened for a catalog title; end it with the Activity client.", [
    field("launchId", GUID, "The launch session's id."),
    field("startTime", TIME, "When the session started."),
])

op("software.getTitles", "GET", "software", client="Software", fn="GetTitles", cred="none",
   doc="Browses the catalog, paged, filtered and sorted. Anonymous; pageSize is clamped to 1..100.",
   params=[
       q("q", STR, "Free search-box text, matched by full-text search over name, description and tags.", name="Search"),
       q("category", STR, "Only titles in this category."),
       q("tag", STR, "Only titles carrying this tag."),
       q("publisherId", GUID, "Only titles of this publisher."),
       q("platform", STR, "Only titles for this platform."),
       q("releaseStatus", STR, "Only titles with this release status."),
       q("sort", STR, "name (default), name_desc, created, created_desc, updated or updated_desc."),
       q("page", INT, "1-based page number (default 1)."),
       q("pageSize", INT, "Items per page (default 20, at most 100)."),
   ],
   returns=PAGE("SoftwareTitle"))

op("software.getTitle", "GET", "software/{id}", client="Software", fn="GetTitle", cred="none",
   doc="Reads one catalog title. Anonymous; 404 when it does not exist.",
   path_docs=TITLE_ID, returns="SoftwareTitle")

op("software.claimFree", "POST", "software/{id}/claim", client="Software", fn="ClaimFree",
   doc="Claims a free title (priceCents 0), granting the caller an entitlement; claiming an owned title is a no-op. A paid title answers 402.",
   path_docs=TITLE_ID)

op("software.getBuilds", "GET", "software/{id}/builds", client="Software", fn="GetBuilds", cred="none",
   doc="Lists a title's builds, newest release first, paged. Anonymous.",
   path_docs=TITLE_ID,
   params=[q("page", INT, "1-based page number (default 1)."),
           q("pageSize", INT, "Items per page (default 20, at most 100).")],
   returns=PAGE("SoftwareBuild"))

op("software.startLaunch", "POST", "software/{id}/launch", client="Software", fn="StartLaunch",
   doc="Opens a launch session for an owned title; close it with Activity()->EndLaunch. 403 without an entitlement.",
   path_docs=TITLE_ID, returns="SoftwareLaunchSession")

op("software.requestDownload", "POST", "software/{id}/download", client="Software", fn="RequestDownload",
   doc="Returns a signed URL for the latest build's first clean asset and records the download; fetching that URL is not an API call. 403 without an entitlement, 404 when there is no build or clean asset.",
   path_docs=TITLE_ID, returns=STR, unwrap="downloadUrl")

# ---------------------------------------------------------------------------------------------
# A title's achievement definitions
# ---------------------------------------------------------------------------------------------

model("TitleAchievement", "An achievement definition of a catalog title as players see it. Secret ones appear only once the caller has unlocked them.", [
    field("id", GUID, "The achievement's id."),
    field("key", STR, "Stable key."),
    field("name", STR, "Display name."),
    field("description", STR, "Description."),
    field("icon", STR, "Icon URL.", opt=True),
    field("secret", BOOL, "Whether it is hidden until unlocked."),
    field("points", INT, "Points it is worth."),
    field("visibility", STR, "Visibility label the publisher set.", opt=True),
    field("criteria", STR, "Unlock criteria text.", opt=True),
])

op("software.getTitleAchievements", "GET", "software/{titleId}/achievements", client="Achievements", fn="GetTitleAchievements",
   cred="optional",
   doc="Lists a catalog title's achievement definitions. Anonymous; signed in, secret achievements the caller has unlocked are included too.",
   path_docs={"titleId": ("TitleId", "The catalog title's id.")},
   returns=LIST("TitleAchievement"))

# ---------------------------------------------------------------------------------------------
# Ratings
# ---------------------------------------------------------------------------------------------

model("RatingSummary", "A game's rating aggregate as the caller sees it.", [
    field("gameKey", STR, "The uniform game key (catalog guid or provider:externalId)."),
    field("average", DOUBLE, "Average stars, to two decimals."),
    field("count", INT, "Number of ratings."),
    field("myStars", INT, "The caller's own stars, when they rated it.", opt=True),
    field("friendsAverage", DOUBLE, "Average stars of the caller's accepted friends; unset when none of them rated it.", opt=True),
    field("friendsCount", INT, "How many of the caller's friends rated it."),
])

model("RatingReview", "One written review.", [
    field("userId", GUID, "The reviewer."),
    field("username", STR, "The reviewer's nickname, or username when they have none."),
    field("stars", INT, "The reviewer's stars (0..5)."),
    field("review", STR, "The review text."),
    field("timestamp", TIME, "When the rating was last changed."),
])

request("RatingSubmission", "Creates or replaces the caller's rating of one game.", [
    field("gameKey", STR, "The uniform game key (at most 300 characters)."),
    field("stars", INT, "Stars, 0..5."),
    field("review", STR, "Review text (at most 4000): unset keeps the existing review, whitespace clears it.", opt=True),
])

request("RatingQuery", "The game keys to read aggregates for.", [
    field("keys", LIST(STR), "Uniform game keys (at most 500 are read)."),
])

op("ratings.rate", "PUT", "me/ratings", client="Ratings", fn="Rate",
   doc="Creates or replaces the caller's rating of a game and returns the game's new aggregate. 400 for a bad key, stars outside 0..5 or an over-long review.",
   body="RatingSubmission", returns="RatingSummary")

op("ratings.query", "POST", "ratings/query", client="Ratings", fn="Query",
   doc="Reads aggregates for a batch of game keys: average, count, the caller's own stars and their friends' average. Games nobody rated are omitted.",
   body="RatingQuery", returns=LIST("RatingSummary"), idempotent=True)

op("ratings.getReviews", "GET", "ratings/reviews", client="Ratings", fn="GetReviews",
   doc="Lists a game's written reviews, newest first. 400 without a key.",
   params=[q("key", STR, "The uniform game key.", opt=False, name="GameKey"),
           q("top", INT, "How many to return (default 10, 1..50).")],
   returns=LIST("RatingReview"))

# ---------------------------------------------------------------------------------------------
# Wishlist
# ---------------------------------------------------------------------------------------------

op("wishlist.list", "GET", "me/wishlist", client="Wishlist", fn="List",
   doc="Lists the catalog title ids on the caller's wishlist, most recently added first.",
   returns=LIST(GUID), unwrap="titleIds")

op("wishlist.add", "PUT", "me/wishlist/{titleId}", client="Wishlist", fn="Add",
   doc="Adds a catalog title to the wishlist; adding it twice is a no-op. 404 for an unknown title.",
   path_docs={"titleId": ("TitleId", "The catalog title's id.")})

op("wishlist.remove", "DELETE", "me/wishlist/{titleId}", client="Wishlist", fn="Remove",
   doc="Removes a catalog title from the wishlist. 404 when it is not on it.",
   path_docs={"titleId": ("TitleId", "The catalog title's id.")})
