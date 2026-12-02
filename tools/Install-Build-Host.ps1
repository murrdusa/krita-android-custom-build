param([string]$Distro='Ubuntu')
$ErrorActionPreference='Stop'
$linuxHome=(& wsl.exe -d $Distro --exec printenv HOME | Out-String).Trim()
if(!$linuxHome.StartsWith('/')){throw 'Ubuntu is not initialized.'}
$script="$linuxHome/krita-tablet-customizations/tools/run-build-host.sh"
& wsl.exe -d $Distro --exec test -f $script
if($LASTEXITCODE -ne 0){throw 'Update the dedicated WSL build checkout first.'}
$taskName='Krita Android Build Watcher'
$hostFolder=Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Codex\KritaBuildHost'
New-Item -ItemType Directory -Force $hostFolder | Out-Null
$launcher=Join-Path $hostFolder 'Start-Build-Host.ps1'
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Start-Build-Host.ps1') -Destination $launcher -Force
$arguments="-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$launcher`" -Distro `"$Distro`""
$action=New-ScheduledTaskAction -Execute "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe" -Argument $arguments
$trigger=New-ScheduledTaskTrigger -AtLogOn -User "$env:USERDOMAIN\$env:USERNAME"
$settings=New-ScheduledTaskSettingsSet -ExecutionTimeLimit ([TimeSpan]::Zero) -MultipleInstances IgnoreNew -StartWhenAvailable -Hidden -RestartCount 999 -RestartInterval ([TimeSpan]::FromMinutes(1))
$principal=New-ScheduledTaskPrincipal -UserId "$env:USERDOMAIN\$env:USERNAME" -LogonType Interactive -RunLevel Limited
Register-ScheduledTask -TaskName $taskName -Action $action -Trigger $trigger -Settings $settings -Principal $principal -Description 'Compile trusted main-branch Krita changes locally and publish successful APKs' -Force | Out-Null
Start-ScheduledTask -TaskName $taskName
Write-Host 'PC build watcher enabled now and at Windows sign-in.'
