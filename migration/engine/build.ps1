[CmdletBinding()]
param([switch]$Offline, [switch]$Test)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    $extra = @()
    if ($Offline) { $extra += '--offline' }
    python runtime.py @extra
    if ($LASTEXITCODE) { throw 'Native library preparation failed' }
    cargo build --locked --release -j 3 @extra
    if ($LASTEXITCODE) { throw 'Native worker build failed' }
    if ($Test) {
        cargo test --locked --release -j 3 @extra
        if ($LASTEXITCODE) { throw 'Native worker tests failed' }
    }
    $target = if ($env:CARGO_TARGET_DIR) { $env:CARGO_TARGET_DIR } else { 'target' }
    Copy-Item "$target/release/senda-worker.exe" '../../artifacts/native-engine/windows/Senda.Worker.exe' -Force
} finally { Pop-Location }
