#!/usr/bin/env bash
# Runs the whole test suite: C++ unit, golden, fuzz and integration tests, then
# the frontend component tests.
#
#   ./scripts/test.sh            run against build/
#   ./scripts/test.sh --asan     run the sanitizer build instead
#   ./scripts/test.sh --backend-only
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

BUILD_DIR=build
FRONTEND=1

for arg in "$@"; do
  case "$arg" in
    --asan)          BUILD_DIR=build-asan ;;
    --debug)         BUILD_DIR=build-debug ;;
    --backend-only)  FRONTEND=0 ;;
    -h|--help)       sed -n '2,8p' "$0"; exit 0 ;;
    *) echo "test.sh: unknown option '$arg'" >&2; exit 2 ;;
  esac
done

if [ ! -d "$BUILD_DIR" ]; then
  echo "test.sh: '$BUILD_DIR' does not exist. Run ./scripts/build.sh first." >&2
  exit 1
fi

JOBS="$( (command -v nproc >/dev/null && nproc) || sysctl -n hw.ncpu 2>/dev/null || echo 2 )"

echo "==> C++ tests ($BUILD_DIR)"
ctest --test-dir "$BUILD_DIR" -j "$JOBS" --output-on-failure

if [ "$FRONTEND" = "1" ]; then
  echo
  echo "==> Frontend tests"
  cd frontend
  if [ ! -d node_modules ]; then
    npm install
  fi
  npm test
fi

echo
echo "All tests passed."
