#!/usr/bin/env python3
"""Generate the API inventory and the plugin's coverage manifest.

The backend is the contract: every REST operation it exposes and every WebSocket protocol it serves
must be reachable from the SDK, or be explicitly classified with a reason. This reads both sides and
writes the manifest, so a new endpoint on the server shows up as a failing check rather than as a
gap nobody noticed.

The backend side is read exactly as the Unity SDK's tools/generate_coverage.py reads it (controller
[Route]/[HttpVerb] attributes, string-constant templates included), and the classification of
not-for-client routes is the Unity SDK's, so both SDKs answer "is this covered?" the same way.

The SDK side is read from the plugin's C++ sources: every FStarhermitRequest::Make(TEXT("area.op"),
TEXT("VERB"), TEXT("route/{x}")) call is one mapped operation, whether generated or hand-written.

Usage: python3 tools/generate_coverage.py [--backend PATH] [--check]
  --check   exit non-zero when any operation is unmapped, or the SDK maps a route the backend lacks.
"""
import argparse
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MODULE = os.path.join(ROOT, "Plugins/Starhermit/Source/Starhermit")

VERBS = ("HttpGet", "HttpPost", "HttpPut", "HttpPatch", "HttpDelete", "HttpHead", "HttpOptions")


def normalise(path: str) -> str:
    """Reduce a route to its shape so both sides compare equal: parameters lose their names."""
    path = path.replace("v{version:apiVersion}", "v1")
    path = re.sub(r"\{[^}]*\}", "{}", path)
    path = re.sub(r"/+", "/", path)
    return "/" + path.strip("/")


def read_backend(root: str):
    controllers = os.path.join(root, "src/Platform.Api/Controllers")
    operations = []
    for filename in sorted(os.listdir(controllers)):
        if not filename.endswith(".cs"):
            continue
        text = open(os.path.join(controllers, filename), encoding="utf-8").read()
        lines = text.split("\n")

        match = re.search(r'\[Route\("([^"]+)"\)\]\s*(?:\[[^\]]*\]\s*)*public\s+(?:sealed\s+)?class', text)
        base = match.group(1) if match else ""

        # A route template may be a string constant, or a constant plus a literal
        # ([HttpGet(Root + "/overview")]); resolve both so such a route cannot hide from the gate.
        constants = dict(re.findall(r'const\s+string\s+(\w+)\s*=\s*"([^"]*)"\s*;', text))

        pending = []
        for raw in lines:
            line = raw.strip()
            verb_match = re.match(r'\[(%s)(?:\("([^"]*)"[^\]]*\))?\]' % "|".join(VERBS), line)
            if verb_match:
                pending.append((verb_match.group(1)[4:].upper(), verb_match.group(2) or ""))
                continue
            constant_match = re.match(r'\[(%s)\((\w+)(?:\s*\+\s*"([^"]*)")?[^\]]*\)\]' % "|".join(VERBS), line)
            if constant_match and constant_match.group(2) in constants:
                template = constants[constant_match.group(2)] + (constant_match.group(3) or "")
                pending.append((constant_match.group(1)[4:].upper(), template))
                continue
            if line.startswith("["):
                continue
            signature = re.match(r'(?:public|internal)\s+(?:async\s+)?[\w<>\[\],\s\?\.]+?\s+(\w+)\s*\(', line)
            if signature and pending:
                for verb, template in pending:
                    route = template[1:] if template.startswith("~/") else base + ("/" + template if template else "")
                    operations.append({
                        "operationId": f"{filename[:-len('Controller.cs')]}.{signature.group(1)}",
                        "method": verb,
                        "path": normalise(route),
                        "source": filename,
                    })
                pending = []
    return operations


MAKE_CALL = re.compile(
    r'FStarhermitRequest::Make\(\s*TEXT\("([A-Za-z]+\.[A-Za-z0-9]+)"\)\s*,\s*TEXT\("(GET|POST|PUT|PATCH|DELETE)"\)\s*,\s*TEXT\("([^"]*)"\)')


def read_sdk(module: str, generated_root=None):
    roots = [module] + ([generated_root] if generated_root else [])
    operations = []
    for root, directory, files in ((r, d, f) for r in roots for d, _, f in os.walk(r)):
        if generated_root and root == module and os.sep + "Generated" in directory:
            continue
        for filename in sorted(files):
            if not filename.endswith((".cpp", ".h")):
                continue
            path = os.path.join(directory, filename)
            text = open(path, encoding="utf-8").read()
            for match in MAKE_CALL.finditer(text):
                operations.append({
                    "operationId": match.group(1),
                    "method": match.group(2),
                    "path": normalise("api/v1/" + match.group(3)),
                    "source": os.path.relpath(path, ROOT),
                })
    unique = {}
    for operation in operations:
        unique.setdefault((operation["method"], operation["path"]), operation)
    return list(unique.values())


SOCKETS = [
    {"protocol": "chat", "path": "/ws/v1/chat", "sdk": "FStarhermitChatConnection"},
    {"protocol": "voice", "path": "/ws/v1/voice", "sdk": "FStarhermitVoiceConnection"},
    {"protocol": "games", "path": "/ws/v1/games", "sdk": "FStarhermitGameConnection"},
    {"protocol": "realtime", "path": "/ws/v1/realtime", "sdk": "FStarhermitRealtimeConnection"},
    {"protocol": "relay", "path": "/ws/v1/relay", "sdk": "FStarhermitRelayConnection"},
    {"protocol": "game-upload", "path": "/ws/v1/game-upload", "sdk": "FStarhermitGameUploadConnection"},
]

RAW = "Reachable through FStarhermitClient::SendRaw."

# Operations the SDK deliberately does not type, with the reason. The Unity SDK's set, plus routes added since its
# 2026-10-26 baseline.
CLASSIFIED = {
    ("POST", "/api/v1/engine/releases/wiki-published"):
        "Server-to-server: a signed GitHub webhook that starts an engine archive pass.",
    ("POST", "/api/v1/plucks/grants"):
        "Operators only: mints Plucks (superadmin and an OAuth session). " + RAW,
    ("POST", "/api/v1/webhooks/email/resend"):
        "Server-to-server: the deployment's email provider posts delivery events here. A game client has no part in it.",
    ("GET", "/api/v1/game-host/{}/fallback/{}"):
        "Served to the browser that hosts a platform-hosted game, not called by a game client.",
    ("GET", "/api/v1/auth/oauth/{}/callback"):
        "Followed by the browser during OAuth, never called by the SDK; its result arrives through the OAuth browser adapter.",
    ("GET", "/api/v1/auth/oauth/{}/authorize"):
        "Opened in a browser rather than called: the SDK builds this URL with Auth().BuildAuthorizeUrl.",
    ("GET", "/api/v1/auth/public-key/verify"):
        "Opened from the verification email: a confirm page that changes nothing. Redeemed by Auth().VerifyPublicKeyRegistration (POST).",
    ("GET", "/api/v1/auth/public-key/revoke/confirm"):
        "Opened from the revocation email: a confirm page that changes nothing. Redeemed by Auth().ConfirmKeyRevocation (POST).",
    ("GET", "/api/v1/auth/oauth/link/confirm"):
        "Opened from the identity-link email: a confirm page that changes nothing. Redeemed by Auth().ConfirmIdentityLink (POST).",
    ("GET", "/api/v1/auth/games/{}/sign-in"):
        "An HTML sign-in chooser a browser game opens in a page of its own. A client building its own buttons reads Auth().GetOAuthProviders.",
    ("GET", "/api/v1/game-host/{}/cache-policy"):
        "Called by the game host's nginx (auth_request) to obtain a hosted file's cache header, not by a game client.",
    ("GET", "/api/v1/game-host/{}/cors-preflight"):
        "Called by the game host's nginx to answer a CORS preflight for a hosted game's files, not by a game client.",
    ("GET", "/api/v1/game-host/{}/remote-object"):
        "Called by the game host's nginx (auth_request) before serving a platform-hosted remote object, not by a game client.",
    ("GET", "/api/v1/game-host/{}/owner-pass"):
        "Proxied by the game host from a disabled game's origin to exchange an owner-pass handoff for a cookie. A client gets the handoff link from BrowserGames().CreateOwnerPass.",
}

CLASSIFIED_PATTERNS = [
    (r"^/api/v1/engine/store(/|$)",
     "Engine release publishing: carries an engine store upload token, never a user's session. Not a game client's."),
    (r"^/api/v1/engine/aot(/|$)",
     "Read by the StarHermit engine runtime and its release tooling to load ahead-of-time WebAssembly artefacts, not by a game client."),
    (r"^/api/v1/moderation/(links|link-hosts)(/|$)",
     "Platform staff only (moderation permission and an OAuth session). Owners read their links' status with BrowserGames().GetLinks. " + RAW),
    (r"^/api/v1/(games/\{\}/generation|me/github-games/\{\}/generation|me/generation|generation|webhooks/generation)(/|$)",
     "Not built: every generation route answers 503 overloaded until providers and payments are chosen (GenerationController). " + RAW),
    (r"^/api/v1/me/github-games/\{\}/analytics/(refunds|wishlists|traffic|regions|platforms|benchmarks|events|funnels|export)(/|$)",
     "Not built: the owner check, then 501 not_implemented (GameAnalyticsController). BrowserGames().GetAnalyticsCatalog reports when it ships. " + RAW),
    (r"^/api/v1/games/\{\}/analytics/events$",
     "Not built: custom event ingestion answers 501 not_implemented until the events, funnels and export reports exist. " + RAW),
]


def classify(method: str, path: str):
    if (method, path) in CLASSIFIED:
        return CLASSIFIED[(method, path)]
    for pattern, reason in CLASSIFIED_PATTERNS:
        if re.search(pattern, path):
            return reason
    return None


def default_backend() -> str:
    """$STARHERMIT_BACKEND, else the sibling checkout ../starhermit."""
    if os.environ.get("STARHERMIT_BACKEND"):
        return os.environ["STARHERMIT_BACKEND"]
    return os.path.join(os.path.dirname(ROOT), "starhermit")


def socket_classes(module: str):
    found = set()
    for directory, _, files in os.walk(module):
        for filename in files:
            if filename.endswith(".h"):
                text = open(os.path.join(directory, filename), encoding="utf-8").read()
                found.update(re.findall(r"class\s+STARHERMIT_API\s+(F\w+Connection)\b", text))
    return found


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--backend", default=default_backend())
    parser.add_argument("--check", action="store_true", help="fail when an operation is unmapped")
    parser.add_argument("--generated-root", help="scan generator output written with --out-root instead of the plugin's Generated directories; writes nothing")
    parser.add_argument("--controllers", help="comma-separated controller files (e.g. ChatController.cs) to report on; others are ignored")
    args = parser.parse_args()

    if not os.path.isdir(os.path.join(args.backend, "src/Platform.Api/Controllers")):
        print(f"backend checkout not found at {args.backend} (set STARHERMIT_BACKEND or --backend)")
        return 2

    backend = read_backend(args.backend)
    sdk = read_sdk(MODULE, args.generated_root)
    sdk_index = {(o["method"], o["path"]): o for o in sdk}
    backend_keys = {(o["method"], o["path"]) for o in backend}
    connections = socket_classes(MODULE)

    mapped, unmapped, classified, socket_routes = [], [], [], []
    for operation in backend:
        if operation["path"].startswith("/ws/"):
            protocol = operation["path"].rsplit("/", 1)[-1]
            connection = next((s["sdk"] for s in SOCKETS if s["protocol"] == protocol), None)
            if connection is not None and connection not in connections:
                connection = None
            socket_routes.append({**operation, "connection": connection})
            if connection is None:
                unmapped.append(operation)
            continue

        key = (operation["method"], operation["path"])
        reason = classify(*key)
        if key in sdk_index:
            mapped.append({**operation, "sdkOperation": sdk_index[key]["operationId"], "sdkSource": sdk_index[key]["source"]})
        elif reason is not None:
            classified.append({**operation, "classification": reason})
        else:
            unmapped.append(operation)

    # A mapping to a route the backend does not serve is a bug too (a typo, or a removed route).
    orphans = [o for o in sdk if (o["method"], o["path"]) not in backend_keys]

    if args.controllers:
        wanted = set(args.controllers.split(","))
        unmapped = [o for o in unmapped if o["source"] in wanted]
        print(f"(reporting on {', '.join(sorted(wanted))} only)")

    manifest = {
        "apiVersion": "v1",
        "generatedFrom": "Platform.Api controllers",
        "operationCount": len(backend),
        "mappedCount": len(mapped),
        "classifiedCount": len(classified),
        "socketRouteCount": len(socket_routes),
        "unmappedCount": len(unmapped),
        "operations": sorted(mapped, key=lambda o: (o["path"], o["method"])),
        "classified": sorted(classified, key=lambda o: (o["path"], o["method"])),
        "unmapped": sorted(unmapped, key=lambda o: (o["path"], o["method"])),
        "orphans": sorted(orphans, key=lambda o: (o["path"], o["method"])),
        "sockets": SOCKETS,
        "socketRoutes": socket_routes,
    }

    if args.generated_root or args.controllers:
        for operation in sorted(unmapped, key=lambda o: (o["path"], o["method"])):
            print(f"  UNMAPPED {operation['method']:6s} {operation['path']}  ({operation['operationId']})")
        for operation in sorted(orphans, key=lambda o: (o["path"], o["method"])):
            print(f"  ORPHAN   {operation['method']:6s} {operation['path']}  ({operation['operationId']} in {operation['source']})")
        print(f"{len(mapped)} mapped, {len(unmapped)} unmapped, {len(orphans)} orphaned (nothing written)")
        return 1 if (args.check and (unmapped or orphans)) else 0

    contracts = os.path.join(ROOT, "contracts")
    os.makedirs(contracts, exist_ok=True)
    with open(os.path.join(contracts, "coverage-manifest.json"), "w", encoding="utf-8") as handle:
        json.dump(manifest, handle, indent=2)
        handle.write("\n")
    with open(os.path.join(contracts, "api-v1-operations.json"), "w", encoding="utf-8") as handle:
        json.dump({"apiVersion": "v1", "operations": backend, "sockets": SOCKETS}, handle, indent=2)
        handle.write("\n")
    docs = os.path.join(ROOT, "Docs")
    os.makedirs(docs, exist_ok=True)
    with open(os.path.join(docs, "api-coverage.md"), "w", encoding="utf-8") as handle:
        handle.write(render_markdown(manifest))

    print(f"{len(backend)} operations: {len(mapped)} REST mapped, {len(socket_routes)} socket routes, "
          f"{len(classified)} classified, {len(unmapped)} unmapped, {len(orphans)} orphaned SDK mappings")
    for operation in manifest["unmapped"]:
        print(f"  UNMAPPED {operation['method']:6s} {operation['path']}  ({operation['operationId']})")
    for operation in manifest["orphans"]:
        print(f"  ORPHAN   {operation['method']:6s} {operation['path']}  ({operation['operationId']} in {operation['source']})")

    return 1 if (args.check and (unmapped or orphans)) else 0


def render_markdown(manifest) -> str:
    lines = [
        "# API coverage",
        "",
        "Generated by `tools/generate_coverage.py` from the backend's controllers and the plugin's C++",
        "sources; `tools/verify.sh` fails when an operation is unmapped. Every operation below is either",
        "mapped to a typed SDK method or classified with a reason.",
        "",
        f"- Operations: **{manifest['operationCount']}**",
        f"- Mapped to a typed method: **{manifest['mappedCount']}**",
        f"- WebSocket routes served by connection classes: **{manifest['socketRouteCount']}**",
        f"- Classified (not for clients, or not built on the backend): **{manifest['classifiedCount']}**",
        f"- Unmapped: **{manifest['unmappedCount']}**",
        "",
        "## WebSocket protocols",
        "",
        "| Protocol | Route | Connection |",
        "| --- | --- | --- |",
    ]
    for socket in manifest["sockets"]:
        lines.append(f"| {socket['protocol']} | `{socket['path']}` | `{socket['sdk']}` |")
    lines += ["", "## REST operations", "", "| Method | Route | SDK operation |", "| --- | --- | --- |"]
    for operation in manifest["operations"]:
        lines.append(f"| {operation['method']} | `{operation['path']}` | `{operation['sdkOperation']}` |")
    lines += ["", "## Classified", "", "| Method | Route | Why |", "| --- | --- | --- |"]
    for operation in manifest["classified"]:
        lines.append(f"| {operation['method']} | `{operation['path']}` | {operation['classification']} |")
    if manifest["unmapped"]:
        lines += ["", "## Unmapped", "", "| Method | Route | Controller action |", "| --- | --- | --- |"]
        for operation in manifest["unmapped"]:
            lines.append(f"| {operation['method']} | `{operation['path']}` | `{operation['operationId']}` |")
    lines.append("")
    return "\n".join(lines)


if __name__ == "__main__":
    sys.exit(main())
