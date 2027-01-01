param([switch]$Installer, [switch]$Offline)
& "$PSScriptRoot/../migration/windows.ps1" -Offline:$Offline -Test -Installer:$Installer
