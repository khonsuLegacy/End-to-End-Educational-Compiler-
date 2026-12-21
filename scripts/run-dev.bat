@echo off
REM ============================================================================
REM  run-dev.bat -- starts the backend and the Vite dev server in two windows.
REM  Close either window to stop that half.
REM ============================================================================
setlocal
cd /d "%~dp0.."

if not exist build\bin\educ_server.exe (
  echo ==^> Backend not built yet; building it
  call scripts\build.bat --backend-only
  if errorlevel 1 exit /b 1
)

if not exist frontend\node_modules (
  echo ==^> Installing frontend dependencies
  pushd frontend
  call npm install
  popd
)

echo ==^> Starting the backend on http://localhost:8080
start "educ_server" cmd /k build\bin\educ_server.exe --port 8080

timeout /t 2 /nobreak >nul

echo ==^> Starting the Vite dev server
start "vite" cmd /k "cd frontend && npm run dev"

echo.
echo Both are starting in their own windows.
echo Open the Vite URL it prints (usually http://localhost:5173).
exit /b 0
