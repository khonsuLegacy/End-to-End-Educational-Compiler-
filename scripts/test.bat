@echo off
REM ============================================================================
REM  test.bat -- runs the C++ test suite, then the frontend component tests.
REM
REM    scripts\test.bat            test the release build
REM    scripts\test.bat --debug    test the debug build
REM
REM  NOTE on -C: with the Visual Studio generator CMake produces a
REM  MULTI-CONFIGURATION build tree, and ctest then needs to be told which
REM  configuration to run. Without -C it reports "No tests were found". Passing
REM  it is harmless for single-config generators (MinGW Makefiles, Ninja),
REM  which simply ignore it.
REM ============================================================================
setlocal
cd /d "%~dp0.."

set BUILD_DIR=build
set CONFIG=Release
if /i "%~1"=="--debug" ( set BUILD_DIR=build-debug& set CONFIG=Debug )

if not exist %BUILD_DIR% (
  echo test.bat: "%BUILD_DIR%" does not exist. Run scripts\build.bat first.
  exit /b 1
)

echo ==^> C++ tests (%CONFIG%)
ctest --test-dir %BUILD_DIR% -C %CONFIG% --output-on-failure
if errorlevel 1 exit /b 1

where npm >nul 2>&1
if errorlevel 1 (
  echo.
  echo npm not found; skipping the frontend tests.
) else (
  echo.
  echo ==^> Frontend tests
  pushd frontend
  if not exist node_modules call npm install
  call npm test
  if errorlevel 1 ( popd & exit /b 1 )
  popd
)

echo.
echo All tests passed.
exit /b 0
