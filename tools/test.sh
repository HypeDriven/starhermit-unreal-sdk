#!/usr/bin/env bash
# Compiles the plugin's engine-independent sources against the UE type stubs in tests/stubs and runs
# the unit tests. Everything under Private/Integration and Public/Integration needs the real engine and is
# excluded here. Usage: tools/test.sh [test-name-filter]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MODULE="$ROOT/Plugins/Starhermit/Source/Starhermit"
BUILD="${STARHERMIT_BUILD_DIR:-$ROOT/build/test}"
# STARHERMIT_GEN_ROOT points at generator output written with --out-root, used instead of the
# plugin's own Generated directories (isolated work on one schema area).
GEN_ROOT="${STARHERMIT_GEN_ROOT:-}"
CXX="${CXX:-g++}"
STD="${STARHERMIT_TEST_STD:-c++17}"
mkdir -p "$BUILD/generated" "$BUILD/obj"

# UHT would write these; the stub build only needs them to exist.
grep -rhoE '#include "[A-Za-z0-9_]+\.generated\.h"' "$MODULE/Public" "$MODULE/Private" 2>/dev/null \
  | sed -E 's/#include "(.*)"/\1/' | sort -u | while read -r name; do : > "$BUILD/generated/$name"; done

INCLUDES=(-I"$ROOT/tests/stubs")
[[ -n "$GEN_ROOT" ]] && INCLUDES+=(-I"$GEN_ROOT/Public")
INCLUDES+=(-I"$MODULE/Public" -I"$MODULE/Private" -I"$BUILD/generated" -I"$ROOT/tests/unit")
FLAGS=(-std="$STD" -O0 -g -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers "${INCLUDES[@]}")

if [[ -n "$GEN_ROOT" ]]; then
  mapfile -t SOURCES < <(find "$MODULE/Private" -name '*.cpp' -not -path '*/Integration/*' -not -path '*/Generated/*' | sort
                         find "$GEN_ROOT/Private/Generated" -name '*.cpp' | sort
                         find "$ROOT/tests/unit" -name '*.cpp' -not -path '*/Generated/*' | sort
                         find "$GEN_ROOT/tests/Generated" -name '*.cpp' | sort)
else
  mapfile -t SOURCES < <(find "$MODULE/Private" -name '*.cpp' -not -path '*/Integration/*' | sort; find "$ROOT/tests/unit" -name '*.cpp' | sort)
fi
OBJECTS=()
pids=()
for src in "${SOURCES[@]}"; do
  rel="${src#$ROOT/}"
  rel="${rel#/}"
  obj="$BUILD/obj/${rel//\//_}.o"
  OBJECTS+=("$obj")
  if [[ ! -f "$obj" || "$src" -nt "$obj" || -n "$(find "$MODULE/Public" "$ROOT/tests" ${GEN_ROOT:+"$GEN_ROOT/Public"} -newer "$obj" -name '*.h' -print -quit)" ]]; then
    "$CXX" "${FLAGS[@]}" -c "$src" -o "$obj" &
    pids+=($!)
    if (( ${#pids[@]} >= $(nproc) )); then wait "${pids[0]}"; pids=("${pids[@]:1}"); fi
  fi
done
for p in "${pids[@]}"; do wait "$p"; done
"$CXX" "${OBJECTS[@]}" -o "$BUILD/starhermit_tests"
"$BUILD/starhermit_tests" "$@"
