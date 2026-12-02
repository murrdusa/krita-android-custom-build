# Windows laptop development, desktop PC builds

The laptop edits a local Git checkout. Pushing committed changes to `main` starts
the existing WSL/Docker compiler on **Murrdusa**. The PC posts its result to the
commit's `local/android-wsl-build` status and the [build dashboard](https://github.com/murrdusa/krita-android-custom-build/issues/1).
Successful APKs are automatically published publicly, as authorized December 2,
2026, to the dedicated [PC builds release](https://github.com/murrdusa/krita-android-custom-build/releases/tag/krita-mobile-studio-pc-builds).
GitHub-hosted Android builds remain manual-only. Failed builds retain the last
successful APK. A successful compile is not a guarantee of phone-level correctness.

## One-time laptop setup

Download [Setup-Laptop.ps1](tools/Setup-Laptop.ps1), then run in PowerShell:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File "$env:USERPROFILE\Downloads\Setup-Laptop.ps1"
```

Setup installs Git/GitHub CLI if needed, asks you to sign in to your GitHub account,
and clones the project into `Documents\Codex\krita-android-custom-build`. Open that
folder in your editor. No Android SDK, Docker, compiler cache, GitHub token file,
or phone data needs to be copied to the laptop. A different directory can be
chosen with `-ClonePath`.

## Work from the laptop

Commit deliberate source changes on `main`, then:

```powershell
.\tools\PC-Build.cmd -Action Build
```

This pushes the commit, waits for **that exact revision**, and downloads the
checksum-verified APK into the ignored `artifacts` folder. Other commands:

```powershell
.\tools\PC-Build.cmd -Action Status
.\tools\PC-Build.cmd -Action Wait
.\tools\PC-Build.cmd -Action Download
```

`Download` retrieves the last successful public PC build. `Wait` requires the
current checkout revision to finish. If a build fails, read the dashboard rather
than repeatedly pushing unchanged source. After resolving an external problem,
an intentional empty commit can request a new attempt. If another PC/laptop has
pushed changes, reconcile with `git pull --rebase` while your working tree is clean.
The helper never commits, force-pushes, or overwrites local edits for you.

## Desktop PC requirements

Leave **Murrdusa powered on, awake, and signed into Windows**, with Docker running.
The scheduled task starts the watcher at sign-in and waits if Docker is not ready.
A separate WSL checkout at `~/krita-tablet-customizations` follows GitHub; it never
overwrites the active Codex checkout. The shared compiler is locked so simultaneous
requests cannot modify generated sources at once. Host Qt lifecycle tests use the
existing build container if WSL lacks Qt development libraries.

PC setup/repair, from this repository in Windows PowerShell:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\Install-Build-Host.ps1
```

To stop unattended builds, stop/disable the `Krita Android Build Watcher` scheduled
task. To stop automatic APK publication, set `AUTO_UPLOAD_SUCCESSFUL_BUILDS=0` in
`APK-UPLOAD-REQUEST.md` and push. Public release notes identify the source commit
and APK SHA-256. Do not put secrets or private artwork into this public repository.
