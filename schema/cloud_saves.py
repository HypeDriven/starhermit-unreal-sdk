"""Versioned per-game cloud saves (CloudSavesController, spec/catalog.html "Cloud saves").

Every save has a strong ETag (its version). Download honours If-None-Match (304 when unchanged);
upload honours If-Match (write only over that version, * = over any save) and If-None-Match: *
(write only when there is no save), answering 412 {error, etag} otherwise. Pass ETags back exactly
as the API returned them, quotes included."""
from dsl import *


GAME_KEY = {"gameKey": ("GameKey", "The game's cloud-save key (a uniform game key, at most 300 characters).")}

model("CloudSaveInfo", "Metadata of a game's cloud save; Exists is false when nothing is stored.", [
    field("exists", BOOL, "Whether a save is stored."),
    field("sizeBytes", INT64, "Size of the stored archive in bytes (0 when none)."),
    field("updatedAt", TIME, "When it was written; unset when none.", opt=True),
    field("etag", STR, "Its version as a quoted strong ETag; empty when none.", opt=True),
])

model("CloudSaveVersion", "What an upload stored.", [
    field("gameKey", STR, "The game's cloud-save key."),
    field("sizeBytes", INT64, "Size of the stored archive in bytes."),
    field("updatedAt", TIME, "When it was written."),
    field("etag", STR, "Its new version as a quoted strong ETag."),
])

request("CloudSaveUpload", "A save archive to store.", [
    field("dataBase64", STR, "The archive bytes, base64-encoded (the size limit applies to the decoded bytes)."),
])

IF_NONE_MATCH = "An ETag the caller holds."

op("cloudSaves.getInfo", "GET", "me/cloud-saves/{gameKey}/info", client="CloudSaves", cred="client", fn="GetInfo",
   doc="Reads whether a save exists, its size, when it was written and its version, without downloading it.",
   path_docs=GAME_KEY, returns="CloudSaveInfo")

op("cloudSaves.download", "GET", "me/cloud-saves/{gameKey}", client="CloudSaves", cred="client", fn="Download",
   doc="Downloads the save archive (application/zip) with its ETag. With If-None-Match naming the current version the answer is 304: success with bNotModified set and no data. 404 when nothing is stored.",
   path_docs=GAME_KEY,
   params=[header("If-None-Match", "The ETag of the save the caller already holds; download only if it changed.", name="IfNoneMatch")],
   accepts_not_modified=True, returns=BYTES)

op("cloudSaves.upload", "PUT", "me/cloud-saves/{gameKey}", client="CloudSaves", cred="client", fn="Upload",
   doc="Creates or replaces the save; unconditional (last write wins) unless If-Match or If-None-Match is set, and then 412 when the stored version does not satisfy it (checked before quotas). 413 save too large, 409 no slot for another game, 507 account total exceeded (each naming the limit), 429 over the per-minute write limit.",
   path_docs=GAME_KEY,
   params=[header("If-Match", "Write only over this version (an ETag the API returned), or * over any existing save.", name="IfMatch"),
           header("If-None-Match", "* to write only when no save exists yet.", name="IfNoneMatch")],
   body="CloudSaveUpload", returns="CloudSaveVersion")

op("cloudSaves.delete", "DELETE", "me/cloud-saves/{gameKey}", client="CloudSaves", fn="Delete",
   doc="Deletes the caller's save slot for a game. Account session only (a launch token is refused); 404 when nothing is stored.",
   path_docs=GAME_KEY)
