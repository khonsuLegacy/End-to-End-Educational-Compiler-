@echo off
REM ============================================================================
REM  build.bat -- builds the backend and the frontend on Windows.
REM
REM    scripts\build.bat                release build of everything
REM    scripts\build.bat --debug        debug build
REM    scripts\build.bat --backend-only skip npm
REM
REM  With MSVC, run this from an "x64 Native Tools Command Prompt for VS".
REM ============================================================================
setlocal enabledelayedexpansion
cd /d "%~dp0.."

set BUILD_TYPE=Release
set BUILD_DIR=build
set FRONTEND=1

:parse
if "%~1"=="" goto parsed
if /i "%~1"=="--debug" ( set BUILD_TYPE=Debug& set BUILD_DIR=build-debug& shift & goto parse )
if /i "%~1"=="--backend-only" ( set FRONTEND=0& shift & goto parse )
echo build.bat: unknown option "%~1"
exit /b 2
:parsed

where cmake >nul 2>&1
if errorlevel 1 (
  echo CMake was not found. Run scripts\check-toolchain.bat for help.
  exit /b 1
)

echo ==^> Configuring (%BUILD_TYPE%)
cmake -B %BUILD_DIR% -DCMAKE_BUILD_TYPE=%BUILD_TYPE%
if errorlevel 1 (
  echo.
  echo Configure failed. Run scripts\check-toolchain.bat to see what is missing.
  exit /b 1
)

echo ==^> Building
cmake --build %BUILD_DIR% --config %BUILD_TYPE% --parallel
if errorlevel 1 exit /b 1

if "%FRONTEND%"=="1" (
  where npm >nul 2>&1
  if errorlevel 1 (
    echo.
    echo npm was not found, so the GUI was not built. The backend and the CLI are ready.
  ) else (
    echo ==^> Building the frontend
    pushd frontend
    if not exist node_modules call npm install
    call npm run build
    popd
  )
)

echo.
echo Done.
echo   server : %BUILD_DIR%\bin\educ_server.exe
echo   cli    : %BUILD_DIR%\bin\educc.exe
echo   tests  : ctest --test-dir %BUILD_DIR% --output-on-failure
exit /b 0
