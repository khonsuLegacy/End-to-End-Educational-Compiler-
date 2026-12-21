#!/usr/bin/env bash
# Starts the backend and the Vite dev server together, and stops both on
# Ctrl+C. The Vite proxy forwards /api to the backend, so open the Vite URL.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

PORT="${EDUC_PORT:-8080}"

if [ ! -x "build/bin/educ_server" ]; then
  echo "==> Backend not built yet; building it"
  ./scripts/build.sh --backend-only
fi

if [ ! -d frontend/node_modules ]; then
  echo "==> Installing frontend dependencies"
  (cd frontend && npm install)
fi

cleanup() {
  echo
  echo "==> Shutting down"
  [ -n "${BACKEND_PID:-}" ] && kill "$BACKEND_PID" 2>/dev/null || true
  [ -n "${FRONTEND_PID:-}" ] && kill "$FRONTEND_PID" 2>/dev/null || true
  wait 2>/dev/null || true
}
trap cleanup EXIT INT TERM

echo "==> Backend on http://localhost:$PORT"
./build/bin/educ_server --port "$PORT" &
BACKEND_PID=$!

sleep 1
if ! kill -0 "$BACKEND_PID" 2>/dev/null; then
  echo "run-dev.sh: the backend failed to start (is port $PORT already in use?)" >&2
  exit 1
fi

echo "==> Frontend dev server (Vite)"
(cd frontend && npm run dev) &
FRONTEND_PID=$!

echo
echo "Open the Vite URL printed above (usually http://localhost:5173)."
echo "Press Ctrl+C to stop both."
wait
