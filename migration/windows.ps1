[CmdletBinding()]
param([switch]$Offline, [switch]$Test, [switch]$Installer)
$ErrorActionPreference = 'Stop'
Push-Location (Split-Path $PSScriptRoot -Parent)
try {
    $out = 'artifacts/publish/senda-native'
    $deps = 'artifacts/native-deps'
    New-Item -Type Directory -Force $deps | Out-Null
    $pins = @(
        @('json.hpp','single_include/nlohmann/json.hpp','AAF127C04CB31C406E5B04A63F1AE89369FCCDE6D8FA7CDDA1ED4F32DFC5DE63'),
        @('json.LICENSE','LICENSE.MIT','46A65CFFD1EA955132D95A8DD921640714A8D6B537D2E4E482D31145AE95B603')
    )
    foreach ($item in $pins) {
        $file = Join-Path $deps $item[0]
        if (!(Test-Path $file) -and !$Offline) {
            Invoke-WebRequest "https://raw.githubusercontent.com/nlohmann/json/v3.12.0/$($item[1])" -OutFile $file
        }
        if ((Get-FileHash $file).Hash -ne $item[2]) { throw "Invalid dependency $file" }
    }
    & ./migration/blood/build.ps1 -Fetch:(!$Offline)
    & ./migration/desktop/build.ps1 -Release -Offline:$Offline
    if ($Test) { & ./migration/desktop/build.ps1 -Test -Release -Offline:$Offline }
    & ./migration/engine/build.ps1 -Offline:$Offline -Test:$Test
    if ($Test) { & ./migration/native/build.cmd test } else { & ./migration/native/build.cmd }
    if ($LASTEXITCODE) { throw 'Windows host build or tests failed' }
    $stage = "artifacts/publish/native-$([guid]::NewGuid().ToString('N'))"
    New-Item -ItemType Directory -Force "$stage/licenses" | Out-Null
    Copy-Item artifacts/native-host/Senda.exe,artifacts/blood/senda_blood.dll,migration/desktop/target/release/senda-ui.exe,THIRD-PARTY-NOTICES.md $stage
    Copy-Item artifacts/native-engine/windows "$stage/engine" -Recurse
    Copy-Item docs/first-run.txt "$stage/LEEME.txt"
    Copy-Item artifacts/blood-tools/LICENSE "$stage/licenses/Blood-MIT.txt"
    Copy-Item artifacts/blood-tools/THIRD-PARTY-NOTICES.md "$stage/licenses/Blood-notices.md"
    Copy-Item artifacts/blood-tools/UNICODE-LICENSE.txt "$stage/licenses/Blood-Unicode.txt"
    Copy-Item "$deps/json.LICENSE" "$stage/licenses/JSON-MIT.txt"
    python migration/native/notices.py "$stage/licenses/rust"
    if ($LASTEXITCODE) { throw 'Rust notices failed' }
    python migration/native/verify.py $stage
    if ($LASTEXITCODE) { throw 'Package verification failed' }
    if ($Test) {
        $check = Start-Process "$stage/Senda.exe" -ArgumentList '--self-test' -WindowStyle Hidden -Wait -PassThru
        if ($check.ExitCode) { throw 'Settings, Blood or DPAPI checks failed' }
    }
    if (Test-Path $out) {
        if ((Get-Item $out).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unexpected link' }
        Rename-Item -LiteralPath $out -NewName "previous-native-$([guid]::NewGuid().ToString('N'))"
    }
    Rename-Item -LiteralPath $stage -NewName 'senda-native'
    if ($Installer) { & ./scripts/build-installer.ps1 -PublishDirectory $out }
    Get-FileHash "$out/Senda.exe","$out/senda-ui.exe","$out/senda_blood.dll","$out/engine/Senda.Worker.exe"
} finally { Pop-Location }
