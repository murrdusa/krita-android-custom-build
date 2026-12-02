param([string]$ClonePath=(Join-Path $env:USERPROFILE 'Documents\Codex\krita-android-custom-build'))
$ErrorActionPreference='Stop'
function Refresh-Path {$env:Path=[Environment]::GetEnvironmentVariable('Path','Machine')+';'+[Environment]::GetEnvironmentVariable('Path','User')}
foreach($dependency in @(@{Command='git';Id='Git.Git'},@{Command='gh';Id='GitHub.cli'})){
 if(!(Get-Command $dependency.Command -ErrorAction SilentlyContinue)){
  if(!(Get-Command winget -ErrorAction SilentlyContinue)){throw 'Install Windows App Installer (winget), then run this script again.'}
  & winget install --id $dependency.Id --exact --source winget --accept-package-agreements --accept-source-agreements
  if($LASTEXITCODE -ne 0){throw "Could not install $($dependency.Id)"};Refresh-Path
 }
 if(!(Get-Command $dependency.Command -ErrorAction SilentlyContinue)){throw "Open a new PowerShell window and run setup again so $($dependency.Command) is on PATH."}
}
$ErrorActionPreference='Continue'
& gh auth status 2>$null
$authExit=$LASTEXITCODE
$ErrorActionPreference='Stop'
if($authExit -ne 0){& gh auth login --hostname github.com --git-protocol https --web;if($LASTEXITCODE -ne 0){throw 'GitHub sign-in was not completed.'}}
& gh auth setup-git --hostname github.com
if($LASTEXITCODE -ne 0){throw 'GitHub Git authentication setup failed.'}
$ClonePath=[IO.Path]::GetFullPath($ClonePath)
if(!(Test-Path -LiteralPath $ClonePath)){
 New-Item -ItemType Directory -Force (Split-Path $ClonePath) | Out-Null
 & git clone --branch main https://github.com/murrdusa/krita-android-custom-build.git $ClonePath
 if($LASTEXITCODE -ne 0){throw 'Clone failed.'}
}elseif(!(Test-Path -LiteralPath (Join-Path $ClonePath '.git'))){throw 'The destination exists and is not a Git checkout. Choose another -ClonePath.'}
$remote=& git -C $ClonePath remote get-url origin
if($remote -notmatch 'murrdusa/krita-android-custom-build(?:\.git)?$'){throw 'The destination is a different repository.'}
$account=& gh api user | ConvertFrom-Json
if(!(& git -C $ClonePath config user.name)){& git -C $ClonePath config user.name $account.login}
if(!(& git -C $ClonePath config user.email)){& git -C $ClonePath config user.email "$($account.id)+$($account.login)@users.noreply.github.com"}
Write-Host "Ready: $ClonePath"
Write-Host 'Edit here, commit on main, then run:'
Write-Host '.\tools\PC-Build.ps1 -Action Build'
Write-Host 'The desktop PC compiles; the laptop downloads the finished APK.'
