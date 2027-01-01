[CmdletBinding()]
param([switch]$Fetch)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$tools = Join-Path $root 'artifacts/blood-tools'
$out = Join-Path $root 'artifacts/blood'
$archive = 'blood-0.0.28-windows-x86_64.zip'
$expected = '096ab95093b94792736121437f43f5eed7a240d14030196c126db79dd1f6aa0b'
$compiler = Join-Path $tools 'bin/blood.exe'

if ($Fetch) {
    New-Item -ItemType Directory -Force -Path $tools | Out-Null
    $zip = Join-Path $tools $archive
    if (!(Test-Path -LiteralPath $zip)) {
        Invoke-WebRequest -Uri "https://github.com/anomalyco/blood/releases/download/v0.0.28/$archive" -OutFile $zip
    }
    if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $expected) {
        throw "Unexpected checksum for $zip"
    }
    tar.exe -xf $zip -C $tools
    if ($LASTEXITCODE) { throw 'Blood extraction failed.' }
}
if (!(Test-Path -LiteralPath $compiler)) { throw "Missing $compiler. Run this script with -Fetch." }
if ((& $compiler --version) -notmatch '^blood 0\.0\.28 ') { throw 'Expected Blood 0.0.28.' }

$oldPath = $env:Path
$oldCpu = $env:BLOOD_CPU
$oldCache = $env:BLOOD_CACHE_DIR
Push-Location $PSScriptRoot
try {
    $env:BLOOD_CPU = 'generic'
    if (!$env:BLOOD_CACHE_DIR) { $env:BLOOD_CACHE_DIR = Join-Path $env:TEMP 'senda-blood-cache' }
    if (!(Get-Command clang.exe -ErrorAction SilentlyContinue)) {
        $env:Path = "$env:ProgramFiles\LLVM\bin;$env:Path"
    }
    # Keep the previous DLL usable if compilation fails. Blood cannot relink
    # an existing DLL on some Windows hosts, so link to a fresh directory.
    $stage = Join-Path $out ([guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $stage -Force | Out-Null
    & $compiler check
    if ($LASTEXITCODE) { throw 'Blood check failed.' }
    & $compiler test
    if ($LASTEXITCODE) { throw 'Blood tests failed.' }
    # Avoid the Clang 23.1.4 loop-vectorization issue at -O2 and -O3.
    & $compiler build senda --offline --release --opt 1 --emit cdylib --emit-header "$stage/senda.h" -o "$stage/senda_blood.dll"
    if ($LASTEXITCODE) { throw 'Blood build failed.' }
    foreach ($file in 'senda.h', 'senda_blood.lib', 'senda_blood.dll') {
        Copy-Item -LiteralPath (Join-Path $stage $file) -Destination $out -Force
    }

} finally {
    Pop-Location
    $env:Path = $oldPath
    $env:BLOOD_CPU = $oldCpu
    $env:BLOOD_CACHE_DIR = $oldCache
}
