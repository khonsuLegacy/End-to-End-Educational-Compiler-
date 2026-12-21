#!/usr/bin/env bash
# Builds the backend (and the frontend, unless --backend-only).
#
#   ./scripts/build.sh                 release build of everything
#   ./scripts/build.sh --debug         debug build
#   ./scripts/build.sh --asan          debug build with ASan + UBSan
#   ./scripts/build.sh --backend-only  skip npm
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

BUILD_TYPE=Release
BUILD_DIR=build
SANITIZERS=OFF
FRONTEND=1

for arg in "$@"; do
  case "$arg" in
    --debug)         BUILD_TYPE=Debug; BUILD_DIR=build-debug ;;
    --asan)          BUILD_TYPE=Debug; BUILD_DIR=build-asan; SANITIZERS=ON ;;
    --backend-only)  FRONTEND=0 ;;
    -h|--help)       sed -n '2,8p' "$0"; exit 0 ;;
    *) echo "build.sh: unknown option '$arg'" >&2; exit 2 ;;
  esac
done

JOBS="$( (command -v nproc >/dev/null && nproc) || sysctl -n hw.ncpu 2>/dev/null || echo 2 )"

echo "==> Configuring ($BUILD_TYPE, sanitizers=$SANITIZERS)"
cmake -B "$BUILD_DIR" \
      -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
      -DEDUC_ENABLE_SANITIZERS="$SANITIZERS"

echo "==> Building with $JOBS job(s)"
cmake --build "$BUILD_DIR" -j "$JOBS"

if [ "$FRONTEND" = "1" ]; then
  echo "==> Building the frontend"
  cd frontend
  if [ ! -d node_modules ]; then
    npm install
  fi
  npm run build
  cd "$ROOT"
fi

echo
echo "Done."
echo "  server : $BUILD_DIR/bin/educ_server"
echo "  cli    : $BUILD_DIR/bin/educc"
echo "  tests  : ctest --test-dir $BUILD_DIR --output-on-failure"
