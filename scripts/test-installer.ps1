param([Parameter(Mandatory = $true)][string]$InstallerPath)
$ErrorActionPreference = 'Stop'
# This test intentionally installs and uninstalls Senda. Run only in an isolated CI account.
if ($env:CI -ne 'true' -or !$env:RUNNER_TEMP) { throw 'Ejecuta esta comprobación únicamente en un runner CI aislado.' }
$installDirectory = Join-Path $env:RUNNER_TEMP 'Senda-install-smoke'
$log = Join-Path $env:RUNNER_TEMP 'Senda-install.log'
$arguments = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/SP-', '/NORESTART', '/NOICONS', '/LANG=english', ('/DIR="' + $installDirectory + '"'), ('/LOG="' + $log + '"'))
$setup = Start-Process -FilePath $InstallerPath -ArgumentList $arguments -WindowStyle Hidden -Wait -PassThru
if ($setup.ExitCode -ne 0) { throw ('Falló la instalación silenciosa: ' + $setup.ExitCode) }
$app = $null
try {
    foreach ($relative in @('Senda.exe', 'senda_blood.dll', 'senda-ui.exe', 'engine/runtimes/vulkan/whisper.dll', 'engine/Senda.Worker.exe')) {
        if (!(Test-Path -LiteralPath (Join-Path $installDirectory $relative))) { throw "Falta el archivo instalado: $relative" }
    }
    $app = Start-Process -FilePath (Join-Path $installDirectory 'Senda.exe') -WorkingDirectory $installDirectory -WindowStyle Hidden -PassThru
    $deadline = [DateTime]::UtcNow.AddSeconds(20)
    do {
        Start-Sleep -Milliseconds 500
        $app.Refresh()
        if ($app.HasExited) { throw ('La aplicación instalada se cerró al iniciar: ' + $app.ExitCode) }
        $ui = Get-Process -Name senda-ui -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq (Join-Path $installDirectory 'senda-ui.exe') } | Select-Object -First 1
        if ($ui -and $ui.MainWindowTitle -in @("Senda — Dictado local", "Senda — Local dictation")) { $title = $ui.MainWindowTitle }
    } while (!$title -and [DateTime]::UtcNow -lt $deadline)
    if (!$title -or !$app.Responding) {
        throw 'La aplicación instalada no abrió la ventana esperada.'
    }
    Write-Output ('Arranque instalado aprobado: ' + $title)
} finally {
    if ($app -and !$app.HasExited) { Stop-Process -Id $app.Id -Force; $app.WaitForExit() }
    $uninstaller = Join-Path $installDirectory 'unins000.exe'
    if (Test-Path -LiteralPath $uninstaller) {
        $uninstall = Start-Process -FilePath $uninstaller -ArgumentList '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' -WindowStyle Hidden -Wait -PassThru
        if ($uninstall.ExitCode -ne 0) { throw ('Falló la desinstalación: ' + $uninstall.ExitCode) }
        if (Test-Path -LiteralPath (Join-Path $installDirectory 'Senda.exe')) { throw 'El ejecutable sigue instalado tras desinstalar.' }
    }
}
