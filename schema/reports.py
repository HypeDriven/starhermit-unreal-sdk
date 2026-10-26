"""Crash and bug reports (GameReportsController). Players file and list their own under
games/{slug}/reports on the Game client (a launch token reaches them); the game's owner reads them,
the container server's output and its crash reports under me/github-games/{id} on BrowserGames.
Errors carry {error} and a Retry-After header on 429."""
from dsl import *


GAME_ID = {"id": ("GameId", "The hosted game's id.")}
REPORT_ID = {"reportId": ("ReportId", "The report's id.")}

# ---- Players ---------------------------------------------------------------------------------

request("ReportAttachmentInput", "A file attached to a report.", [
    field("fileName", STR, "The file's name.", opt=True),
    field("contentType", STR, "Its media type; served back as octet-stream unless it is a safe type.", opt=True),
    field("dataBase64", STR, "The file's bytes as base64; required and non-empty."),
])

request("ReportInput", "A crash or bug report to file.", [
    field("kind", STR, "crash or bug."),
    field("title", STR, "A title of at most 200 characters."),
    field("description", STR, "What happened; bounded by the game's limit.", opt=True),
    field("clientVersion", STR, "The game build's version.", opt=True),
    field("platform", STR, "The platform the game ran on.", opt=True),
    field("userAgent", STR, "The client's user agent; the request's own is used when unset.", opt=True),
    field("buildId", STR, "The build id.", opt=True),
    field("sessionId", GUID, "The game session it happened in.", opt=True),
    field("attachments", LIST("ReportAttachmentInput"), "Attached files (logs, screenshots); bounded by the game's limits.", opt=True),
])

model("ReportReceipt", "The report just filed.", [
    field("id", GUID, "The report's id."),
    field("kind", STR, "crash or bug."),
    field("status", STR, "Its status."),
    field("createdAt", TIME, "When it was filed."),
])

model("MyReport", "One of the caller's own reports and its status.", [
    field("id", GUID, "The report's id."),
    field("kind", STR, "crash or bug."),
    field("status", STR, "open, acknowledged or resolved."),
    field("title", STR, "Its title."),
    field("createdAt", TIME, "When it was filed."),
    field("updatedAt", TIME, "When it last changed."),
])

op("games.fileReport", "POST", "games/{slug}/reports", client="Game", fn="FileReport", cred="client",
   doc="Files a crash or bug report for the game, attachments included as base64. Answers 201; 413 past the game's size limits, 429 with Retry-After past the daily allowance.",
   body="ReportInput", returns="ReportReceipt")

op("games.getMyReports", "GET", "games/{slug}/reports/mine", client="Game", fn="ListMyReports", cred="client",
   doc="Lists the caller's own reports for the game and their status, newest first.",
   returns=LIST("MyReport"))

# ---- Owners: player reports ------------------------------------------------------------------

model("ReportSummary", "A player report in the owner's list.", [
    field("id", GUID, "The report's id."),
    field("kind", STR, "crash or bug."),
    field("status", STR, "open, acknowledged or resolved."),
    field("title", STR, "Its title."),
    field("reporterUserId", GUID, "Who filed it."),
    field("reporterName", STR, "The reporter's display name.", opt=True),
    field("clientVersion", STR, "The game build's version.", opt=True),
    field("platform", STR, "The platform.", opt=True),
    field("attachmentCount", INT, "How many files are attached."),
    field("sizeBytes", INT64, "The report's stored size."),
    field("createdAt", TIME, "When it was filed."),
    field("updatedAt", TIME, "When it last changed."),
])

model("ReportAttachment", "A file attached to a report.", [
    field("id", GUID, "The attachment's id."),
    field("fileName", STR, "Its file name."),
    field("contentType", STR, "Its media type."),
    field("sizeBytes", INT64, "Its size."),
])

model("ReportDetail", "A player report in full.", [
    field("id", GUID, "The report's id."),
    field("kind", STR, "crash or bug."),
    field("status", STR, "open, acknowledged or resolved."),
    field("title", STR, "Its title."),
    field("description", STR, "What happened."),
    field("reporterUserId", GUID, "Who filed it."),
    field("reporterName", STR, "The reporter's display name.", opt=True),
    field("clientVersion", STR, "The game build's version.", opt=True),
    field("platform", STR, "The platform.", opt=True),
    field("userAgent", STR, "The client's user agent.", opt=True),
    field("buildId", STR, "The build id.", opt=True),
    field("sessionId", GUID, "The game session it happened in.", opt=True),
    field("sizeBytes", INT64, "The report's stored size."),
    field("createdAt", TIME, "When it was filed."),
    field("updatedAt", TIME, "When it last changed."),
    field("attachments", LIST("ReportAttachment"), "Attached files; download one with GetReportAttachment."),
])

request("ReportStatusInput", "A report's new status.", [
    field("status", STR, "open, acknowledged or resolved."),
])

op("browserGames.getReports", "GET", "me/github-games/{id}/reports", client="BrowserGames", fn="ListReports",
   doc="Lists the player reports filed for a hosted game, one page at a time.", path_docs=GAME_ID,
   params=[q("kind", STR, "crash or bug."), q("status", STR, "open, acknowledged or resolved."),
           q("page", INT, "1-based page (default 1)."), q("pageSize", INT, "Items per page (default 20).")],
   returns=PAGE("ReportSummary"))

op("browserGames.getReport", "GET", "me/github-games/{id}/reports/{reportId}", client="BrowserGames", fn="GetReport",
   doc="Reads one player report with its attachment list.", path_docs={**GAME_ID, **REPORT_ID}, returns="ReportDetail")

op("browserGames.getReportAttachment", "GET", "me/github-games/{id}/reports/{reportId}/attachments/{attachmentId}", client="BrowserGames",
   fn="GetReportAttachment",
   doc="Downloads one attachment as bytes. It is a file a stranger chose: never render it unsandboxed.",
   path_docs={**GAME_ID, **REPORT_ID, "attachmentId": ("AttachmentId", "The attachment's id.")}, returns=BYTES)

op("browserGames.setReportStatus", "PATCH", "me/github-games/{id}/reports/{reportId}", client="BrowserGames", fn="SetReportStatus",
   doc="Sets a report's status and returns the report.", path_docs={**GAME_ID, **REPORT_ID},
   body="ReportStatusInput", returns="ReportDetail")

op("browserGames.deleteReport", "DELETE", "me/github-games/{id}/reports/{reportId}", client="BrowserGames", fn="DeleteReport",
   doc="Deletes a report and its attachments.", path_docs={**GAME_ID, **REPORT_ID})

# ---- Owners: container output and crashes ----------------------------------------------------

model("ContainerLogs", "The game server container's recent output.", [
    field("source", STR, "Where the output was read from."),
    field("deploymentStatus", STR, "The deployment's status.", opt=True),
    field("capturedAt", TIME, "When the output was captured.", opt=True),
    field("truncated", BOOL, "Whether older output was cut."),
    field("logs", STR, "The output."),
])

model("ContainerCrashSummary", "A crash of the game server, as the deployment supervisor recorded it.", [
    field("id", GUID, "The crash report's id."),
    field("occurredAt", TIME, "When it crashed."),
    field("kind", STR, "What kind of crash."),
    field("exitCode", INT, "The exit code, when it exited.", opt=True),
    field("detail", STR, "What the supervisor saw."),
    field("imageDigest", STR, "The image that crashed."),
    field("restartCount", INT, "Restarts so far."),
    field("affectedSessions", INT, "Game sessions it took down."),
    field("logLength", INT, "Length of the captured output."),
    field("logsTruncated", BOOL, "Whether the captured output was cut."),
])

model("ContainerCrashDetail", "A game server crash with its captured output.", [
    field("id", GUID, "The crash report's id."),
    field("occurredAt", TIME, "When it crashed."),
    field("kind", STR, "What kind of crash."),
    field("exitCode", INT, "The exit code, when it exited.", opt=True),
    field("detail", STR, "What the supervisor saw."),
    field("imageDigest", STR, "The image that crashed."),
    field("restartCount", INT, "Restarts so far."),
    field("affectedSessions", INT, "Game sessions it took down."),
    field("logsTruncated", BOOL, "Whether the captured output was cut."),
    field("logs", STR, "The captured output."),
])

op("browserGames.getContainerLogs", "GET", "me/github-games/{id}/container/logs", client="BrowserGames", fn="GetContainerLogs",
   doc="Reads the game server container's recent output. 409 when the game has no container server, 502 when the output cannot be read right now.",
   path_docs=GAME_ID, params=[q("tail", INT, "How many trailing lines to read.")], returns="ContainerLogs")

op("browserGames.getContainerCrashes", "GET", "me/github-games/{id}/container/crashes", client="BrowserGames", fn="ListContainerCrashes",
   doc="Lists the game server's crash reports, one page at a time.", path_docs=GAME_ID,
   params=[q("page", INT, "1-based page (default 1)."), q("pageSize", INT, "Items per page (default 20).")],
   returns=PAGE("ContainerCrashSummary"))

op("browserGames.getContainerCrash", "GET", "me/github-games/{id}/container/crashes/{crashId}", client="BrowserGames", fn="GetContainerCrash",
   doc="Reads one game server crash report with its captured output.",
   path_docs={**GAME_ID, "crashId": ("CrashId", "The crash report's id.")}, returns="ContainerCrashDetail")
