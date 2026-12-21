@echo off
REM ============================================================================
REM  check-toolchain.bat -- reports what is installed and what is missing.
REM  Run this first if a build fails; it tells you exactly which tool to get.
REM ============================================================================
setlocal enabledelayedexpansion
echo.
echo ===== Educational Compiler: toolchain check =====
echo.

set MISSING=0

echo [1/5] CMake (3.19 or newer required)
where cmake >nul 2>&1
if errorlevel 1 (
  echo       NOT FOUND
  echo       Install:  winget install Kitware.CMake
  echo                 or https://cmake.org/download/
  set MISSING=1
) else (
  for /f "tokens=3" %%v in ('cmake --version ^| findstr /r /c:"cmake version"') do echo       found %%v
)
echo.

echo [2/5] Git (CMake fetches the dependencies with it)
where git >nul 2>&1
if errorlevel 1 (
  echo       NOT FOUND
  echo       Install:  winget install Git.Git
  set MISSING=1
) else (
  for /f "tokens=3" %%v in ('git --version') do echo       found %%v
)
echo.

echo [3/5] A C++17 compiler
REM  Three ways to have one, checked in order:
REM    a) cl.exe on PATH   -- a Developer Command Prompt
REM    b) Visual Studio installed with the C++ tools, found via vswhere.
REM       cl.exe is NOT on PATH in a normal cmd window, but that does not
REM       matter: CMake picks the "Visual Studio" generator, which locates the
REM       compiler itself. Building from a plain cmd works.
REM    c) g++ on PATH      -- MinGW-w64
set HAVE_COMPILER=0

where cl >nul 2>&1
if not errorlevel 1 (
  echo       found MSVC ^(cl.exe on PATH -- Developer Command Prompt^)
  set HAVE_COMPILER=1
)

if "!HAVE_COMPILER!"=="0" (
  set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
  if exist "!VSWHERE!" (
    set "VSPATH="
    for /f "usebackq tokens=*" %%p in (`"!VSWHERE!" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2^>nul`) do set "VSPATH=%%p"
    if not "!VSPATH!"=="" (
      echo       found Visual Studio C++ tools
      echo       at !VSPATH!
      echo       A normal cmd window is fine: CMake uses the Visual Studio
      echo       generator, which finds the compiler without needing PATH.
      set HAVE_COMPILER=1
    ) else (
      echo       Visual Studio is installed, but WITHOUT the C++ tools.
      echo       Rerun the installer and add "Desktop development with C++":
      echo         winget install Microsoft.VisualStudio.2022.BuildTools -e --override ^
"--quiet --wait --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
      echo       If you just installed it, RESTART YOUR PC and try again.
    )
  )
)

if "!HAVE_COMPILER!"=="0" (
  where g++ >nul 2>&1
  if not errorlevel 1 (
    for /f "tokens=*" %%v in ('g++ --version ^| findstr /r /c:"g++"') do echo       found %%v
    set HAVE_COMPILER=1
  )
)

if "!HAVE_COMPILER!"=="0" (
  echo       NOT FOUND
  echo       Option A ^(recommended^): Visual Studio Build Tools
  echo         winget install Microsoft.VisualStudio.2022.BuildTools -e --override ^
"--quiet --wait --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
  echo         Restart your PC afterwards, then run this check again.
  echo       Option B: MinGW-w64 via MSYS2
  echo         winget install MSYS2.MSYS2
  echo         then in the MSYS2 UCRT64 shell:
  echo           pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake
  set MISSING=1
)
echo.

echo [4/5] Node.js 18 or newer (for the GUI only)
where node >nul 2>&1
if errorlevel 1 (
  echo       NOT FOUND ^(the backend and the CLI still build without it^)
  echo       Install:  winget install OpenJS.NodeJS.LTS
) else (
  for /f "tokens=*" %%v in ('node --version') do echo       found %%v
)
echo.

echo [5/5] Internet access
echo       CMake downloads Crow, Asio, nlohmann/json, GoogleTest and SQLite
echo       from github.com on the first configure. A proxy or an offline
echo       machine will fail there.
echo.

if "!MISSING!"=="1" (
  echo RESULT: something required is missing -- see above.
  exit /b 1
) else (
  echo RESULT: everything required is present. Run scripts\build.bat
  exit /b 0
)
