param([switch]$Test, [switch]$Release, [switch]$Offline)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    # GPUI 0.3.0 uses two unstable std APIs. Adapt verified sources in target
    # only, leaving the system toolchain and Cargo cache unchanged.
    $pins = @{
        'gpui-macros' = '162FC413A9240AF4AF03D54E03EB4D0F27854334243891DBCB53BF4A50662DFE'
        'gpui' = '92C8921628E3982138048A3F759D156040A440CA299C99977A8472E4C311035C'
    }
    New-Item -ItemType Directory -Force target | Out-Null
    foreach ($crate in $pins.Keys) {
        $archive = "target/$crate-0.3.0.crate"
        if (!(Test-Path $archive)) {
            $homeDir = if ($env:CARGO_HOME) { $env:CARGO_HOME } else { Join-Path $HOME .cargo }
            $cached = Resolve-Path "$homeDir/registry/cache/index.crates.io-*/$crate-0.3.0.crate" -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($cached) { Copy-Item $cached.Path $archive }
            elseif (!$Offline) { Invoke-WebRequest "https://static.crates.io/crates/$crate/$crate-0.3.0.crate" -OutFile $archive }
        }
        if ((Get-FileHash $archive).Hash -ne $pins[$crate]) { throw "Invalid $crate archive" }
        $dir = "target/$crate-0.3.0"
        if (Test-Path "$dir/.stable-v2") { continue }
        tar -xf $archive -C target
        if ($LASTEXITCODE) { throw "Cannot extract $crate" }
        if ($crate -eq 'gpui') {
            $file = Resolve-Path "$dir/src/app.rs"
            $text = [IO.File]::ReadAllText($file).Replace('mem::{self, DropGuard},','mem,').Replace('DropGuard::new','scopeguard::guard').Replace('DropGuard','scopeguard::ScopeGuard')
            Add-Content "$dir/Cargo.toml" "`n[dependencies.scopeguard]`nversion = '1.2'"
        } else {
            $file = Resolve-Path "$dir/src/derive_inspector_reflection.rs"
            $text = [IO.File]::ReadAllText($file).Replace("line.trim_prefix(' ')", "line.strip_prefix(' ').unwrap_or(&line)")
        }
        [IO.File]::WriteAllText($file, $text)
        New-Item -ItemType File "$dir/.stable-v2" | Out-Null
    }
    $params = @('build','-j','5')
    if ($Test) { $params[0] = 'test' }
    if ($Release) { $params += '--release' }
    if ($Offline) { $params += '--offline' }
    cargo @params --locked
    if ($LASTEXITCODE) { throw 'GPUI build failed' }
} finally { Pop-Location }
