param([ValidateSet('Build','Status','Wait','Download')][string]$Action='Status',[string]$Revision,[int]$TimeoutMinutes=90)
$ErrorActionPreference='Stop'
$repoRoot=Split-Path $PSScriptRoot
$repository='murrdusa/krita-android-custom-build'
$tag='krita-mobile-studio-pc-builds'
$asset='krita-android-custom-arm64-debug.apk'
if(!(Get-Command gh -ErrorAction SilentlyContinue)){throw 'Run Setup-Laptop.ps1 first.'}
if(!$Revision){$Revision=(& git -C $repoRoot rev-parse HEAD).Trim();if($LASTEXITCODE -ne 0){throw 'Cannot identify checkout revision.'}}
function Read-Build {
 $raw=& gh api "repos/$repository/commits/$Revision/status"
 if($LASTEXITCODE -ne 0){throw 'Could not read GitHub build status.'}
 return ($raw | ConvertFrom-Json).statuses | Where-Object context -eq 'local/android-wsl-build' | Select-Object -First 1
}
if($Action -eq 'Build'){
 $branch=(& git -C $repoRoot branch --show-current).Trim()
 if($branch -ne 'main'){throw 'Merge your work into main before requesting the PC build.'}
 if((& git -C $repoRoot status --porcelain --untracked-files=normal)){throw 'Commit your changes first; this command never commits files automatically.'}
 & git -C $repoRoot push origin main
 if($LASTEXITCODE -ne 0){throw 'Push failed. Pull/reconcile remote changes before retrying.'}
 $Action='Wait'
}
if($Action -eq 'Status'){
 $build=Read-Build
 if(!$build){Write-Host "PC has not reported $($Revision.Substring(0,10)) yet. Check that it is powered on and signed in."}
 else{$build | Select-Object state,description,target_url | Format-List}
 exit
}
if($Action -eq 'Wait'){
 $deadline=(Get-Date).AddMinutes($TimeoutMinutes)
 do {
  $build=Read-Build
  if($build -and $build.state -eq 'failure'){throw "PC build failed: $($build.target_url)"}
  if($build -and $build.state -eq 'success'){break}
  Write-Host "Waiting for PC build $($Revision.Substring(0,10)) ..."
  Start-Sleep -Seconds 30
 }while((Get-Date) -lt $deadline)
 if(!$build -or $build.state -ne 'success'){throw 'Timed out. Check the PC is awake, signed in, and Docker is running.'}
}
$metadata=& gh release view $tag --repo $repository --json 'body,url' | ConvertFrom-Json
if($LASTEXITCODE -ne 0){throw 'No published successful PC build is available yet.'}
if($Action -eq 'Wait' -and !$metadata.body.Contains($Revision)){throw 'The published APK is for another revision. Check the release notes before downloading.'}
$folder=Join-Path $repoRoot 'artifacts';New-Item -ItemType Directory -Force $folder | Out-Null
& gh release download $tag --repo $repository --pattern $asset --dir $folder --clobber
if($LASTEXITCODE -ne 0){throw 'APK download failed.'}
if($metadata.body -notmatch '(?i)APK SHA-256:.*?([0-9a-f]{64})'){throw 'The release has no APK checksum.'}
$expected=$Matches[1];$apk=Join-Path $folder $asset
if((Get-FileHash -LiteralPath $apk -Algorithm SHA256).Hash -ne $expected){throw 'Downloaded APK checksum does not match the release.'}
Write-Host "Verified APK: $apk"
Write-Host $metadata.url
