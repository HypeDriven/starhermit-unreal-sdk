"""StarHermit engine releases published by the developer wiki (EngineReleasesController,
spec/engine-releases.html). Anonymous and cacheable: both routes answer an ETag and honour
If-None-Match with a 304."""
from dsl import *


model("EngineReleaseApi", "The engine scripting API version a release implements.", [
    field("major", INT, "Major API version."),
    field("minor", INT, "Minor API version."),
])

model("EngineWebRelease", "The web runtime of a release.", [
    field("base", STR, "Base URL of the web runtime on the wiki."),
    field("manifestIntegrity", STR, "Subresource-integrity hash of the web manifest."),
])

model("EngineNativeRelease", "One platform's native runtime of a release.", [
    field("manifestUrl", STR, "URL of the native manifest on the wiki."),
    field("manifestSha256", STR, "SHA-256 of the native manifest, hex."),
])

model("EngineRelease", "One engine release. A revoked release is still listed, with the reason.", [
    field("version", STR, "Exact version, e.g. 1.0.0."),
    field("api", "EngineReleaseApi", "The scripting API it implements."),
    field("revoked", BOOL, "Whether the release has been withdrawn."),
    field("revokedReason", STR, "Why it was withdrawn.", opt=True),
    field("date", STR, "Release date as the wiki writes it."),
    field("web", "EngineWebRelease", "The web runtime; unset for a native-only release.", opt=True),
    field("native", MAP("EngineNativeRelease"), "Native runtimes keyed by platform (e.g. windows-x64)."),
])

model("EngineReleaseList", "Every release the wiki lists, newest first.", [
    field("releases", LIST("EngineRelease"), "The releases, newest first, revoked ones included."),
])

op("engine.listReleases", "GET", "engine/releases", client="EngineReleases", fn="ListReleases", cred="none",
   doc="Lists every engine release, newest first. Answers 503 with Retry-After until the platform has read the list from the wiki. Send If-None-Match with a held ETag to get a 304 (Status 304 on the result, empty value) when nothing changed.",
   params=[header("If-None-Match", "An ETag from an earlier answer.", name="IfNoneMatch")],
   accepts_not_modified=True, returns="EngineReleaseList")

op("engine.getRelease", "GET", "engine/releases/{release}", client="EngineReleases", fn="GetRelease", cred="none",
   doc="Reads one release by its exact version; 404 when the wiki does not list it.",
   path_docs={"release": ("Version", "Exact version, e.g. 1.0.0.")},
   params=[header("If-None-Match", "An ETag from an earlier answer.", name="IfNoneMatch")],
   accepts_not_modified=True, returns="EngineRelease")
