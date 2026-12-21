# ============================================================================
#  run-dev.ps1 -- starts the backend and the Vite dev server, and stops both
#  when you press Ctrl+C. The PowerShell equivalent of scripts/run-dev.sh.
#
#    pwsh -File scripts/run-dev.ps1
#    powershell -ExecutionPolicy Bypass -File scripts\run-dev.ps1
# ============================================================================
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$port = if ($env:EDUC_PORT) { $env:EDUC_PORT } else { 8080 }

$server = Join-Path $root 'build\bin\educ_server.exe'
if (-not (Test-Path $server)) {
    Write-Host '==> Backend not built yet; building it'
    & (Join-Path $PSScriptRoot 'build.bat') --backend-only
    if ($LASTEXITCODE -ne 0) { throw 'build failed' }
}

if (-not (Test-Path (Join-Path $root 'frontend\node_modules'))) {
    Write-Host '==> Installing frontend dependencies'
    Push-Location frontend; npm install; Pop-Location
}

$processes = @()
try {
    Write-Host "==> Backend on http://localhost:$port"
    $processes += Start-Process -FilePath $server -ArgumentList '--port', $port -PassThru -NoNewWindow

    Start-Sleep -Seconds 2

    Write-Host '==> Frontend dev server (Vite)'
    $processes += Start-Process -FilePath 'cmd.exe' `
        -ArgumentList '/c', 'npm run dev' `
        -WorkingDirectory (Join-Path $root 'frontend') -PassThru -NoNewWindow

    Write-Host ''
    Write-Host 'Open the Vite URL printed above (usually http://localhost:5173).'
    Write-Host 'Press Ctrl+C to stop both.'

    while ($true) {
        Start-Sleep -Seconds 1
        if ($processes | Where-Object { $_.HasExited }) { break }
    }
}
finally {
    Write-Host ''
    Write-Host '==> Shutting down'
    foreach ($p in $processes) {
        if ($p -and -not $p.HasExited) {
            Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
        }
    }
}
