"""A hosted game's analytics, for its owner (GameAnalyticsController, spec/game-analytics.html), under
me/github-games/{id}/analytics on BrowserGames. Anyone but the owner gets 404; reads are rate limited
(429). Aggregates only. Days are yyyy-MM-dd strings; ranges default to the last days ending today and
a range that is backwards or too long is 400.

Only the built reports are mapped: the others (refunds, wishlists, traffic, regions, platforms,
benchmarks, events, funnels, export) and POST
games/{slug}/analytics/events answer 501 not_implemented until the platform has their data; the
catalog says which reports are available."""
from dsl import *


GAME_ID = {"id": ("GameId", "The hosted game's id.")}


def _range():
    return [q("from", STR, "First day, yyyy-MM-dd, inclusive."), q("to", STR, "Last day, yyyy-MM-dd, inclusive (default today).")]


def _series():
    return _range() + [q("interval", STR, "day (default), week or month.")]


model("AnalyticsReport", "One analytics report and whether it is built.", [
    field("name", STR, "The report's name, e.g. overview."),
    field("path", STR, "Its route below the game, e.g. analytics/overview."),
    field("status", STR, "available or not_implemented."),
    field("description", STR, "What it shows."),
])

model("AnalyticsDistribution", "Summary statistics of a set of values.", [
    field("count", INT, "How many values."),
    field("mean", DOUBLE, "Mean.", opt=True),
    field("median", DOUBLE, "Median.", opt=True),
    field("p75", DOUBLE, "75th percentile.", opt=True),
    field("p90", DOUBLE, "90th percentile.", opt=True),
    field("max", DOUBLE, "Maximum.", opt=True),
])

model("AnalyticsCount", "A count under a key.", [
    field("key", STR, "The key."),
    field("count", INT, "The count."),
])

model("AnalyticsOverview", "Headline figures for a range.", [
    field("from", STR, "First day, yyyy-MM-dd."),
    field("to", STR, "Last day, yyyy-MM-dd."),
    field("activePlayers", INT, "Distinct players in the range."),
    field("newPlayers", INT, "Players whose first launch fell in the range."),
    field("returningPlayers", INT, "Active players who were not new."),
    field("sessions", INT64, "Launches."),
    field("playtimeMinutes", INT64, "Minutes played in completed sessions."),
    field("averageDailyActivePlayers", DOUBLE, "Average daily active players over the days begun.", opt=True),
    field("peakDailyActivePlayers", INT, "The busiest day's players."),
    field("peakDailyActivePlayersOn", STR, "That day, yyyy-MM-dd.", opt=True),
    field("peakConcurrentPlayers", INT, "Peak concurrent players."),
    field("peakConcurrentPlayersAt", TIME, "When the peak was.", opt=True),
    field("medianSessionMinutes", DOUBLE, "Median completed session length.", opt=True),
    field("averagePlaytimeMinutesPerPlayer", DOUBLE, "Average minutes per player.", opt=True),
    field("playingNow", INT, "Players believed to be playing now."),
    field("lifetimePlayers", INT, "Distinct players ever."),
    field("livenessWindowHours", INT, "How long an unended launch counts as still playing."),
    field("ratingCount", INT, "Ratings held."),
    field("ratingAverage", DOUBLE, "Average stars.", opt=True),
    field("crashReports", INT, "Player crash reports in the range."),
    field("bugReports", INT, "Player bug reports in the range."),
    field("serverCrashes", INT, "Server crashes in the range."),
])

model("AnalyticsPlayersPoint", "Player figures for one bucket.", [
    field("from", STR, "First day of the bucket."),
    field("to", STR, "Last day of the bucket."),
    field("days", INT, "Days in the bucket."),
    field("activePlayers", INT, "Distinct players."),
    field("newPlayers", INT, "New players."),
    field("returningPlayers", INT, "Returning players."),
    field("sessions", INT64, "Launches."),
    field("playtimeMinutes", INT64, "Minutes played."),
    field("peakConcurrentPlayers", INT, "Peak concurrent players."),
    field("peakConcurrentPlayersAt", TIME, "When the peak was.", opt=True),
])

model("AnalyticsPlayers", "Players per day, week or month.", [
    field("from", STR, "First day."),
    field("to", STR, "Last day."),
    field("interval", STR, "day, week or month."),
    field("livenessWindowHours", INT, "How long an unended launch counts as still playing."),
    field("points", LIST("AnalyticsPlayersPoint"), "One point per bucket."),
])

model("AnalyticsRetentionCell", "Retention on one day after first play.", [
    field("day", INT, "Days after first play."),
    field("retained", INT, "Players who came back that day; unset when the day has not happened yet.", opt=True),
    field("rate", DOUBLE, "Retained as a fraction of the cohort.", opt=True),
])

model("AnalyticsRetentionCohort", "The players who first played on one day.", [
    field("date", STR, "Their first day, yyyy-MM-dd."),
    field("players", INT, "Cohort size."),
    field("days", LIST("AnalyticsRetentionCell"), "Retention by day."),
])

model("AnalyticsRetention", "Day 1, 3, 7, 14 and 30 retention per cohort.", [
    field("from", STR, "First day."),
    field("to", STR, "Last day."),
    field("days", LIST(INT), "The retention days reported."),
    field("summary", LIST("AnalyticsRetentionCell"), "Retention across all cohorts."),
    field("cohorts", LIST("AnalyticsRetentionCohort"), "One per day of new players."),
])

model("AnalyticsBand", "Players whose playtime falls in one band.", [
    field("band", STR, "The band's label."),
    field("fromMinutes", DOUBLE, "Its lower bound in minutes."),
    field("players", INT, "Players in it."),
])

model("AnalyticsPlaytime", "How long sessions last and how much each player plays.", [
    field("from", STR, "First day."),
    field("to", STR, "Last day."),
    field("completedSessions", INT, "Sessions with a recorded end."),
    field("unendedSessions", INT, "Sessions without one."),
    field("sessionMinutes", "AnalyticsDistribution", "Completed session lengths."),
    field("playerMinutes", "AnalyticsDistribution", "Minutes per player."),
    field("playersWithoutCompletedSessions", INT, "Players with no completed session."),
    field("playerBands", LIST("AnalyticsBand"), "Players by playtime band."),
])

model("AnalyticsStars", "Ratings with one star count.", [
    field("stars", INT, "1-5."),
    field("count", INT, "Ratings."),
])

model("AnalyticsRatingsPoint", "Rating activity in one bucket.", [
    field("from", STR, "First day."),
    field("to", STR, "Last day."),
    field("days", INT, "Days in the bucket."),
    field("newRatings", INT, "Ratings first made."),
    field("ratings", INT, "Ratings made or changed."),
    field("averageStars", DOUBLE, "Average stars of those.", opt=True),
])

model("AnalyticsRatings", "The star distribution and rating activity over time.", [
    field("from", STR, "First day."),
    field("to", STR, "Last day."),
    field("interval", STR, "day, week or month."),
    field("count", INT, "Ratings held."),
    field("average", DOUBLE, "Average stars.", opt=True),
    field("withReview", INT, "Ratings with a written review."),
    field("distribution", LIST("AnalyticsStars"), "Ratings by stars."),
    field("points", LIST("AnalyticsRatingsPoint"), "One point per bucket."),
])

model("AnalyticsAchievement", "How many players unlocked one achievement.", [
    field("id", GUID, "The achievement's id."),
    field("key", STR, "Its key."),
    field("name", STR, "Its name."),
    field("origin", STR, "Where it is defined."),
    field("secret", BOOL, "Whether it is secret."),
    field("points", INT, "Its points."),
    field("unlocks", INT, "Players who unlocked it."),
    field("unlockRate", DOUBLE, "Unlocks as a fraction of players.", opt=True),
])

model("AnalyticsAchievements", "Unlock counts per achievement.", [
    field("hasServerBackend", BOOL, "Whether the game has a server backend (achievements need one)."),
    field("players", INT, "Players of the game."),
    field("achievements", LIST("AnalyticsAchievement"), "One per achievement."),
])

model("AnalyticsMatchSize", "Matches with one player count.", [
    field("players", INT, "Players in the match."),
    field("matches", INT, "Matches."),
])

model("AnalyticsMatchesPoint", "Match counts in one bucket.", [
    field("from", STR, "First day."),
    field("to", STR, "Last day."),
    field("days", INT, "Days in the bucket."),
    field("started", INT, "Matches started."),
    field("completed", INT, "Matches completed."),
    field("abandoned", INT, "Matches abandoned."),
])

model("AnalyticsMatches", "Matches started, finished and abandoned.", [
    field("from", STR, "First day."),
    field("to", STR, "Last day."),
    field("interval", STR, "day, week or month."),
    field("hasServerBackend", BOOL, "Whether the game has a server backend."),
    field("started", INT, "Matches started."),
    field("completed", INT, "Matches completed."),
    field("abandoned", INT, "Matches abandoned."),
    field("active", INT, "Matches still running."),
    field("abandonReasons", LIST("AnalyticsCount"), "Abandoned matches by reason."),
    field("completedMatchMinutes", "AnalyticsDistribution", "Completed match lengths."),
    field("playersPerMatch", LIST("AnalyticsMatchSize"), "Matches by player count."),
    field("points", LIST("AnalyticsMatchesPoint"), "One point per bucket."),
])

model("AnalyticsQueue", "Matchmaking figures for one queue.", [
    field("queue", STR, "The queue key."),
    field("tickets", INT, "Tickets."),
    field("matched", INT, "Tickets matched."),
    field("medianWaitSeconds", DOUBLE, "Median wait of matched tickets.", opt=True),
])

model("AnalyticsMatchmaking", "Matchmaking tickets over the retention window.", [
    field("hasServerBackend", BOOL, "Whether the game has a server backend."),
    field("windowHours", INT, "The hours covered (what tickets are kept for)."),
    field("tickets", INT, "Tickets."),
    field("matched", INT, "Matched."),
    field("cancelled", INT, "Cancelled."),
    field("expired", INT, "Expired."),
    field("queued", INT, "Still queued."),
    field("matchedWaitSeconds", "AnalyticsDistribution", "Waits of matched tickets."),
    field("longestCurrentWaitSeconds", DOUBLE, "The longest wait of a queued ticket.", opt=True),
    field("queues", LIST("AnalyticsQueue"), "Per queue."),
])

model("AnalyticsStabilityPoint", "Reports and crashes in one bucket.", [
    field("from", STR, "First day."),
    field("to", STR, "Last day."),
    field("days", INT, "Days in the bucket."),
    field("crashReports", INT, "Player crash reports."),
    field("bugReports", INT, "Player bug reports."),
    field("serverCrashes", INT, "Server crashes."),
])

model("AnalyticsStability", "Player crash and bug reports and server crashes over time.", [
    field("from", STR, "First day."),
    field("to", STR, "Last day."),
    field("interval", STR, "day, week or month."),
    field("crashReports", INT, "Player crash reports."),
    field("bugReports", INT, "Player bug reports."),
    field("serverCrashes", INT, "Server crashes."),
    field("sessionsAffectedByServerCrashes", INT, "Game sessions server crashes took down."),
    field("launches", INT64, "Launches in the range."),
    field("crashReportsPerThousandLaunches", DOUBLE, "Crash reports per 1000 launches.", opt=True),
    field("serverCrashKinds", LIST("AnalyticsCount"), "Server crashes by kind."),
    field("playerReportRetentionDays", DOUBLE, "How long player reports are kept, in days."),
    field("serverCrashRetentionDays", DOUBLE, "How long server crash reports are kept, in days."),
    field("points", LIST("AnalyticsStabilityPoint"), "One point per bucket."),
])

model("AnalyticsLanguages", "The platform language of the players in a range.", [
    field("from", STR, "First day."),
    field("to", STR, "Last day."),
    field("players", INT, "Players in the range."),
    field("languages", LIST("AnalyticsCount"), "Players by language."),
])

ROOT = "me/github-games/{id}/analytics"

op("analytics.getCatalog", "GET", ROOT, client="BrowserGames", fn="GetAnalyticsCatalog",
   doc="Lists every analytics report and whether it is available or not_implemented, so a client can lay out its tabs from one call.",
   path_docs=GAME_ID, returns=LIST("AnalyticsReport"), unwrap="reports")

op("analytics.getOverview", "GET", ROOT + "/overview", client="BrowserGames", fn="GetAnalyticsOverview",
   doc="Reads headline figures for a range: players, sessions, playtime, peaks, ratings and stability. 400 for a bad range.",
   path_docs=GAME_ID, params=_range(), returns="AnalyticsOverview")

op("analytics.getPlayers", "GET", ROOT + "/players", client="BrowserGames", fn="GetAnalyticsPlayers",
   doc="Reads active, new and returning players, sessions, playtime and peak concurrency per day, week or month. 400 for a bad range or interval.",
   path_docs=GAME_ID, params=_series(), returns="AnalyticsPlayers")

op("analytics.getRetention", "GET", ROOT + "/retention", client="BrowserGames", fn="GetAnalyticsRetention",
   doc="Reads day 1, 3, 7, 14 and 30 retention for each day's new players. 400 for a bad range.",
   path_docs=GAME_ID, params=_range(), returns="AnalyticsRetention")

op("analytics.getPlaytime", "GET", ROOT + "/playtime", client="BrowserGames", fn="GetAnalyticsPlaytime",
   doc="Reads how long sessions last and how much each player plays. 400 for a bad range.",
   path_docs=GAME_ID, params=_range(), returns="AnalyticsPlaytime")

op("analytics.getRatings", "GET", ROOT + "/ratings", client="BrowserGames", fn="GetAnalyticsRatings",
   doc="Reads the star distribution and rating activity over time. 400 for a bad range or interval.",
   path_docs=GAME_ID, params=_series(), returns="AnalyticsRatings")

op("analytics.getAchievements", "GET", ROOT + "/achievements", client="BrowserGames", fn="GetAnalyticsAchievements",
   doc="Reads how many players have unlocked each achievement.",
   path_docs=GAME_ID, returns="AnalyticsAchievements")

op("analytics.getMatches", "GET", ROOT + "/matches", client="BrowserGames", fn="GetAnalyticsMatches",
   doc="Reads matches started, finished and abandoned, how long they last and how many play in each. 400 for a bad range or interval.",
   path_docs=GAME_ID, params=_series(), returns="AnalyticsMatches")

op("analytics.getMatchmaking", "GET", ROOT + "/matchmaking", client="BrowserGames", fn="GetAnalyticsMatchmaking",
   doc="Reads matchmaking tickets, how they ended and how long players waited, per queue, over the ticket retention window.",
   path_docs=GAME_ID, returns="AnalyticsMatchmaking")

op("analytics.getStability", "GET", ROOT + "/stability", client="BrowserGames", fn="GetAnalyticsStability",
   doc="Reads player crash and bug reports and server crashes over time. 400 for a bad range or interval.",
   path_docs=GAME_ID, params=_series(), returns="AnalyticsStability")

op("analytics.getLanguages", "GET", ROOT + "/languages", client="BrowserGames", fn="GetAnalyticsLanguages",
   doc="Reads the platform language of the players in a range. 400 for a bad range.",
   path_docs=GAME_ID, params=_range(), returns="AnalyticsLanguages")


# ---- Money (whole Plucks) -----------------------------------------------------------------------

model("AnalyticsMoneyDay", "One day's sales, in Plucks.", [
    field("day", STR, "The day, yyyy-MM-dd."),
    field("units", INT, "Sales."),
    field("gross", INT64, "What players paid."),
    field("fee", INT64, "The platform's commission."),
    field("net", INT64, "What the owner received."),
])

model("AnalyticsSales", "Access sold to a priced game.", [
    field("from", STR, "First day, yyyy-MM-dd."),
    field("to", STR, "Last day, yyyy-MM-dd."),
    field("currency", STR, "The currency."),
    field("currentPrice", INT64, "Today's price; unset while the game is free.", opt=True),
    field("units", INT, "Sales."),
    field("gross", INT64, "What players paid."),
    field("fee", INT64, "The platform's commission."),
    field("net", INT64, "What the owner received."),
    field("days", LIST("AnalyticsMoneyDay"), "Per day."),
])

model("AnalyticsItemSales", "One item's sales.", [
    field("itemKey", STR, "The item."),
    field("units", INT, "Sales."),
    field("gross", INT64, "What players paid."),
    field("net", INT64, "What the owner received."),
])

model("AnalyticsMonetization", "In-game item purchases.", [
    field("from", STR, "First day, yyyy-MM-dd."),
    field("to", STR, "Last day, yyyy-MM-dd."),
    field("currency", STR, "The currency."),
    field("purchases", INT, "Purchases."),
    field("payingPlayers", INT, "Distinct players who paid."),
    field("activePlayers", INT, "Distinct players in the range."),
    field("conversion", DOUBLE, "Share of active players who paid.", opt=True),
    field("gross", INT64, "What players paid."),
    field("fee", INT64, "The platform's commission."),
    field("net", INT64, "What the owner received."),
    field("revenuePerPayingPlayer", DOUBLE, "Revenue per paying player.", opt=True),
    field("items", LIST("AnalyticsItemSales"), "Per item."),
    field("days", LIST("AnalyticsMoneyDay"), "Per day."),
])


# ---- Performance --------------------------------------------------------------------------------

_TIMES = [
    field("frameAvgMs", DOUBLE, "Mean frame time.", opt=True),
    field("frameP95Ms", DOUBLE, "95th percentile frame time.", opt=True),
    field("scriptAvgMs", DOUBLE, "Mean script time.", opt=True),
    field("scriptP95Ms", DOUBLE, "95th percentile script time.", opt=True),
    field("renderP95Ms", DOUBLE, "95th percentile render time.", opt=True),
]


def _group(key, doc):
    return [
        field(key, STR, doc),
    ] + (_RUNTIME if key == "gpu" else []) + [
        field("environments", INT, "Distinct hardware and display combinations."),
        field("samples", INT64, "Samples."),
        field("samplesSinceUpdate", INT64, "Samples since the last deploy."),
    ] + _TIMES + [
        field("cpuLoad", DOUBLE, "CPU load, 0 to 1.", opt=True),
        field("gpuLoad", DOUBLE, "GPU load, 0 to 1.", opt=True),
        field("cappedShare", DOUBLE, "Share of samples that ran at their frame cap.", opt=True),
    ]


_RUNTIME = [field("runtime", STR, "The runtime.")]

model("AnalyticsPerformanceTotals", "Performance across every player. Times are milliseconds.", [
    field("profiles", INT, "Distinct settings and hardware combinations."),
    field("environments", INT, "Distinct hardware and display combinations."),
    field("samples", INT64, "Samples."),
    field("samplesSinceUpdate", INT64, "Samples since the last deploy."),
] + _TIMES + [
    field("cappedShare", DOUBLE, "Share of samples that ran at their frame cap.", opt=True),
])

model("AnalyticsPerformanceRuntime", "Performance on one runtime.", _group("runtime", "The runtime, e.g. web or windows."))
model("AnalyticsPerformanceGpu", "Performance on one GPU.", _group("gpu", "The GPU."))
model("AnalyticsPerformanceDisplay", "Performance at one display class.", _group("displayClass", "The display class, e.g. 1080p."))

model("AnalyticsPerformanceProfile", "One settings and hardware combination.", [
    field("profileId", STR, "The profile."),
    field("runtime", STR, "The runtime."),
    field("cpu", STR, "CPU."),
    field("cpuCores", INT, "CPU cores.", opt=True),
    field("gpu", STR, "GPU."),
    field("memoryGb", INT, "System memory.", opt=True),
    field("browser", STR, "Browser family.", opt=True),
    field("displayClass", STR, "Display class.", opt=True),
    field("refreshHz", INT, "Refresh rate.", opt=True),
    field("graphicsApi", STR, "Graphics API.", opt=True),
    field("engineVersion", STR, "Engine version.", opt=True),
    field("settings", JSON, "The settings."),
    field("samples", INT64, "Samples."),
] + _TIMES + [
    field("heldCapFps", INT, "Highest frame cap held.", opt=True),
])

model("AnalyticsPerformance", "How fast the game runs on players' devices, weighted toward the latest deploy.", [
    field("gameUpdatedAt", TIME, "The deploy the figures follow.", opt=True),
    field("totals", "AnalyticsPerformanceTotals", "Across every player."),
    field("byRuntime", LIST("AnalyticsPerformanceRuntime"), "Per runtime."),
    field("byGpu", LIST("AnalyticsPerformanceGpu"), "Per GPU."),
    field("byDisplay", LIST("AnalyticsPerformanceDisplay"), "Per display class."),
    field("slowest", LIST("AnalyticsPerformanceProfile"), "The slowest combinations."),
    field("scriptHeavy", LIST("AnalyticsPerformanceProfile"), "The combinations where scripts cost most."),
])

op("analytics.getSales", "GET", ROOT + "/sales", client="BrowserGames", fn="GetAnalyticsSales",
   doc="Reads access sold for Plucks: units, gross, commission and net, per day. 400 for a bad range.",
   path_docs=GAME_ID, params=_range(), returns="AnalyticsSales")

op("analytics.getMonetization", "GET", ROOT + "/monetization", client="BrowserGames", fn="GetAnalyticsMonetization",
   doc="Reads in-game item purchases, paying players, conversion and revenue per item and per day. 400 for a bad range.",
   path_docs=GAME_ID, params=_range(), returns="AnalyticsMonetization")

op("analytics.getPerformance", "GET", ROOT + "/performance", client="BrowserGames", fn="GetAnalyticsPerformance",
   doc="Reads frame, script and render time from players' devices, by runtime, GPU and display, with the slowest combinations.",
   path_docs=GAME_ID, returns="AnalyticsPerformance")
