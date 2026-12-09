param(
  [ValidateSet('lint','test','build','verify','flash','smoke','all')][string]$Stage = 'all',
  [string]$Port = ''
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$logDir = Join-Path $root '.pipeline\logs'
New-Item -ItemType Directory -Path $logDir -Force | Out-Null
$timestamp = Get-Date -Format 'yyyy-MM-dd_HH-mm-ss'
$logFile = Join-Path $logDir "$timestamp`_$Stage.log"
Start-Transcript -Path $logFile -Append | Out-Null

function Step($name, [scriptblock]$body) {
  Write-Host "=== $name ===" -ForegroundColor Cyan
  & $body
  if ($LASTEXITCODE -ne 0) { throw "Stage '$name' failed (exit $LASTEXITCODE)" }
}

function Lint {
  Step 'lint' {
    python scripts/lint.py 2>&1 | ForEach-Object { Write-Host $_ }
  }
}
function Test {
  Step 'test (host)' {
    $cc = (Get-Command gcc -ErrorAction SilentlyContinue)
    if (-not $cc) { throw 'gcc not found for host tests. Install: winget install BrechtSanders.WinLibs.POSIX.UCRT, then open a new PowerShell (check gcc --version).' }
    python scripts/../test/host/run_tests.py 2>&1 | ForEach-Object { Write-Host $_ }
  }
}
function Build {
  Step 'build' {
    if (-not $env:IDF_PATH) {
      $ErrorActionPreference = 'Continue'
      if (-not $env:IDF_TOOLS_PATH) { $env:IDF_TOOLS_PATH = 'C:\Espressif' }
      $env:PATH = "$env:IDF_TOOLS_PATH\tools\idf-python\3.11.2;$env:PATH"
      . "$env:IDF_TOOLS_PATH\frameworks\esp-idf-v5.4.4\export.ps1" *> $null
      $ErrorActionPreference = 'Stop'
      if (-not (Get-Command idf.py -ErrorAction SilentlyContinue)) { throw 'Could not activate the ESP-IDF environment (export.ps1)' }
    }
    idf.py set-target esp32s3
    idf.py build 2>&1 | Tee-Object .pipeline/build.log
  }
}
function Verify {
  Step 'verify' {
    python scripts/verify_build.py build 2>&1 | ForEach-Object { Write-Host $_ }
  }
}
function Flash {
  Step 'flash' {
    if (-not $Port) { throw 'Specify -Port COMx' }
    idf.py -p $Port flash 2>&1 | ForEach-Object { Write-Host $_ }
  }
}
function Smoke {
  Step 'smoke' {
    if (-not $Port) { throw 'Specify -Port COMx' }
    python scripts/smoke_test.py --port $Port 2>&1 | ForEach-Object { Write-Host $_ }
  }
}

try {
switch ($Stage) {
  'lint'   { Lint }
  'test'   { Test }
  'build'  { Build }
  'verify' { Verify }
  'flash'  { Flash }
  'smoke'  { Smoke }
  'all' {
    Lint; Test; Build; Verify; Flash; Smoke
    $dirty = git status --porcelain
    if ($dirty) { throw 'Working tree not clean: commit first, then run the pipeline' }
    (git rev-parse 'HEAD^{tree}') | Set-Content -NoNewline .pipeline/green
    Write-Host 'PIPELINE GREEN - push allowed' -ForegroundColor Green
  }
}
}
finally {
  Stop-Transcript | Out-Null
  Copy-Item -Path $logFile -Destination (Join-Path $logDir 'latest.log') -Force
}
