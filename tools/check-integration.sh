#!/usr/bin/env bash
# Syntax-only check of the engine integration (Public/Private/Integration) against hand-written
# declarations of the engine APIs it uses (tests/engine-stubs). Weaker than a real engine build: it
# proves the integration code is consistent with the plugin's own types and with the engine API as
# written in the stubs, not with the engine itself. UHT's GENERATED_BODY typedefs (Super, ThisClass)
# are injected textually into a scratch copy, since there is no UHT here.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MODULE="$ROOT/Plugins/Starhermit/Source/Starhermit"
OUT="${STARHERMIT_BUILD_DIR:-$ROOT/build}/integration-check"
CXX="${CXX:-g++}"
rm -rf "$OUT" && mkdir -p "$OUT/Public/Integration" "$OUT/Private/Integration" "$OUT/generated"

python3 - "$MODULE" "$OUT" <<'PY'
import os, re, sys
module, out = sys.argv[1], sys.argv[2]
for side in ("Public", "Private"):
    src = os.path.join(module, side, "Integration")
    for name in os.listdir(src):
        text = open(os.path.join(src, name), encoding="utf-8").read()
        text = text.replace(", ESPMode::ThreadSafe>", ">")
        def inject(m):
            return m.group(0).replace("GENERATED_BODY()", f"typedef {m.group(2)} Super; typedef {m.group(1)} ThisClass;")
        text = re.sub(r"class\s+STARHERMIT_API\s+(\w+)\s*:\s*public\s+(\w+)\s*\{\s*GENERATED_BODY\(\)", inject, text)
        open(os.path.join(out, side, "Integration", name), "w", encoding="utf-8").write(text)
PY

grep -rhoE '#include "[A-Za-z0-9_]+\.generated\.h"' "$MODULE" | sed -E 's/#include "(.*)"/\1/' | sort -u | while read -r n; do : > "$OUT/generated/$n"; done

FLAGS=(-std=c++17 -fsyntax-only -Wall -Wextra -Werror -Wno-unused-parameter
       -I"$OUT/Public" -I"$ROOT/tests/engine-stubs" -I"$ROOT/tests/stubs" -I"$MODULE/Public" -I"$MODULE/Private" -I"$OUT/generated"
       -include "$ROOT/tests/engine-stubs/EngineStubs.h")
status=0
for src in "$OUT"/Private/Integration/*.cpp; do
  if "$CXX" "${FLAGS[@]}" "$src"; then echo "  ok   $(basename "$src")"; else status=1; echo "  FAIL $(basename "$src")"; fi
done
exit $status
