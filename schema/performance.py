"""Performance telemetry (GamePerformanceController, spec/performance-telemetry.html): what settings a
game runs with on what hardware, how fast, and which settings hold a target frame rate there. Nothing
that names a player is stored. A dedicated server's token is refused."""
from dsl import *


model("PerformanceDisplay", "The drawing surface, before any render scale.", [
    field("width", INT, "Width in device pixels (1-16384).", opt=True),
    field("height", INT, "Height in device pixels (1-16384).", opt=True),
], write=True)

request("PerformanceSystem", "The hardware, as far as the game can tell; leave unknown members unset.", [
    field("cpu", STR, "CPU name.", opt=True),
    field("cpuCores", INT, "CPU cores.", opt=True),
    field("gpu", STR, "GPU name.", opt=True),
    field("memoryGb", DOUBLE, "System memory in GB.", opt=True),
    field("browser", STR, "Browser, on the web.", opt=True),
    field("display", "PerformanceDisplay", "The drawing surface.", opt=True),
    field("refreshHz", DOUBLE, "Display refresh rate.", opt=True),
    field("graphicsApi", STR, "e.g. vulkan, d3d12, metal or webgpu.", opt=True),
    field("deviceKind", STR, "desktop, laptop, tablet or phone.", opt=True),
    field("gpuTflops", DOUBLE, "Estimated GPU throughput.", opt=True),
    field("gpuMemoryGb", DOUBLE, "GPU memory in GB.", opt=True),
    field("unifiedMemory", BOOL, "Whether the GPU shares system memory.", opt=True),
])

request("PerformanceProfileRequest", "The settings in use on this hardware.", [
    field("runtime", STR, "web, windows, linux, macos or android."),
    field("engineVersion", STR, "The engine's version.", opt=True),
    field("system", "PerformanceSystem", "The hardware."),
    field("settings", JSON, "The quality settings, a JSON object of at most 8 KB. Leave the frame cap out of it."),
    field("graphics", JSON, "Graphics vector {schema, level, trim, vector}; a malformed one is dropped, not refused.", opt=True),
])

model("PerformanceNormalizedSystem", "The hardware as the platform stored it.", [
    field("runtime", STR, "The runtime."),
    field("cpu", STR, "CPU name.", opt=True),
    field("cpuCores", INT, "CPU cores.", opt=True),
    field("gpu", STR, "GPU name.", opt=True),
    field("memoryGb", INT, "System memory, rounded to a power of two.", opt=True),
    field("browser", STR, "Browser family.", opt=True),
    field("displayClass", STR, "Drawing-surface class, 360p to 8k.", opt=True),
    field("refreshHz", INT, "Refresh rate, rounded to a standard one.", opt=True),
    field("graphicsApi", STR, "Graphics API.", opt=True),
    field("deviceKind", STR, "Kind of device.", opt=True),
    field("gpuTflops", DOUBLE, "GPU throughput, quantised.", opt=True),
    field("gpuMemoryGb", INT, "GPU memory, rounded to a power of two.", opt=True),
    field("unifiedMemory", BOOL, "Whether the GPU shares system memory.", opt=True),
])

model("PerformanceGraphics", "The graphics vector as the platform stored it.", [
    field("schema", INT, "Catalogue schema."),
    field("level", STR, "Named level it came from.", opt=True),
    field("trim", INT, "Automatic trim, 0 to 4.", opt=True),
    field("vector", JSON, "Setting id to 0-100, in steps of 5."),
])

model("PerformanceProfile", "The shared ids of these settings on this hardware.", [
    field("profileId", STR, "Report samples under this id."),
    field("environmentId", STR, "The hardware, runtime and display."),
    field("system", "PerformanceNormalizedSystem", "The hardware as stored."),
    field("graphics", "PerformanceGraphics", "The graphics vector as stored; unset when none was sent or it was dropped.", opt=True),
])

model("PerformanceTiming", "A timing over one window, in milliseconds.", [
    field("avg", DOUBLE, "Mean.", opt=True),
    field("p95", DOUBLE, "95th percentile.", opt=True),
    field("p99", DOUBLE, "99th percentile.", opt=True),
], write=True)

request("PerformanceSample", "One window of measurements. Do not send a window the app was suspended in.", [
    field("profileId", STR, "The registered profile."),
    field("mode", STR, "auto or custom.", opt=True),
    field("maxFps", INT, "The frame cap; unset or 0 when uncapped.", opt=True),
    field("windowSeconds", INT, "Length of the window.", opt=True),
    field("frameMs", "PerformanceTiming", "Frame time."),
    field("scriptMs", "PerformanceTiming", "The game's own script time.", opt=True),
    field("renderMs", "PerformanceTiming", "Render time.", opt=True),
    field("cpuLoad", DOUBLE, "CPU load, 0 to 1.", opt=True),
    field("gpuLoad", DOUBLE, "GPU load, 0 to 1.", opt=True),
    field("vsync", BOOL, "Whether vsync was on.", opt=True),
    field("passMs", JSON, "Mean GPU milliseconds per render pass, with a timer member saying how they were measured.", opt=True),
])

request("PerformanceRecommendationRequest", "Asks which settings hold a frame rate.", [
    field("runtime", STR, "web, windows, linux, macos or android."),
    field("system", "PerformanceSystem", "The hardware."),
    field("targetFps", INT, "The frame rate to hold."),
])

model("PerformanceCandidate", "Settings that hold the target.", [
    field("profileId", STR, "The profile they were measured under."),
    field("settings", JSON, "The settings, as they were registered."),
    field("frameP95Ms", DOUBLE, "95th percentile frame time.", opt=True),
    field("heldCapFps", INT, "Highest frame cap held.", opt=True),
    field("samples", INT64, "Samples behind it."),
    field("source", STR, "exact, larger-display or similar (an estimate from other hardware)."),
    field("displayClass", STR, "The display class it was measured at.", opt=True),
])

model("PerformanceRecommendation", "The settings players on this hardware hold the target with.", [
    field("environmentId", STR, "The caller's environment."),
    field("targetFps", INT, "The target."),
    field("recommended", "PerformanceCandidate", "The best candidate; unset without data.", opt=True),
    field("candidates", LIST("PerformanceCandidate"), "Up to ten, best first."),
])

op("games.registerPerformanceProfile", "POST", "games/{slug}/performance/profiles", client="Game", fn="RegisterPerformanceProfile", cred="client", idempotent=True,
   doc="Registers the current settings on the current hardware; the same combination always answers the same ids. Call it at start and on every settings or display change. 429 past the game's profile cap.",
   body="PerformanceProfileRequest", returns="PerformanceProfile")

op("games.recordPerformanceSample", "POST", "games/{slug}/performance/samples", client="Game", fn="RecordPerformanceSample", cred="client",
   doc="Reports one window of measurements. 404 for a profile this game never registered, 400 for an impossible timing.",
   body="PerformanceSample")

op("games.getPerformanceRecommendation", "POST", "games/{slug}/performance/recommendation", client="Game", fn="GetPerformanceRecommendation", cred="client", idempotent=True,
   doc="Reads the settings players on this hardware hold a frame rate with.",
   body="PerformanceRecommendationRequest", returns="PerformanceRecommendation")
