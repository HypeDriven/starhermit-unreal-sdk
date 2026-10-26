#!/usr/bin/env bash
# The whole gate, runnable without Unreal Engine:
#   1. generated code matches schema/ (no hand edits, no stale output)
#   2. engine-independent code compiles as C++17 and C++20 with -Wall -Wextra -Werror; unit tests pass
#   3. the engine integration passes a syntax-only check against tests/engine-stubs
#   4. every backend operation is mapped or classified (needs the backend checkout)
# Usage: tools/verify.sh [--skip-coverage]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

echo "== generate (drift check)"
python3 tools/generate_sdk.py --check

echo "== unit tests (C++17)"
STARHERMIT_BUILD_DIR="$ROOT/build/test" ./tools/test.sh | tail -1

echo "== unit tests (C++20)"
STARHERMIT_TEST_STD=c++20 STARHERMIT_BUILD_DIR="$ROOT/build/test-cpp20" ./tools/test.sh | tail -1

echo "== integration syntax check (engine stubs)"
./tools/check-integration.sh

if [[ "${1:-}" != "--skip-coverage" ]]; then
  echo "== API coverage"
  python3 tools/generate_coverage.py --check
fi
echo "verify: OK"
