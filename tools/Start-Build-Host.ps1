param([string]$Distro='Ubuntu')
$ErrorActionPreference='Stop'
Start-Transcript -Path (Join-Path $PSScriptRoot 'host-startup.log') -Append | Out-Null
if(!(Get-Process -Name 'Docker Desktop' -ErrorAction SilentlyContinue)){
 $dockerExecutable=@((Join-Path $env:LOCALAPPDATA 'Programs\DockerDesktop\Docker Desktop.exe'),(Join-Path $env:ProgramFiles 'Docker\Docker\Docker Desktop.exe')) | Where-Object {Test-Path -LiteralPath $_} | Select-Object -First 1
 if($dockerExecutable){Start-Process -FilePath $dockerExecutable -WindowStyle Hidden}
}
$linuxHome=(& wsl.exe -d $Distro --exec printenv HOME | Out-String).Trim()
if(!$linuxHome.StartsWith('/')){throw 'Ubuntu is not initialized.'}
& wsl.exe -d $Distro --exec bash "$linuxHome/krita-tablet-customizations/tools/run-build-host.sh"
exit $LASTEXITCODE
