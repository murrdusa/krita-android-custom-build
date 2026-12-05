# User-authorized public PC builds

AUTO_UPLOAD_SUCCESSFUL_BUILDS=0
UPLOAD_REQUEST_ID=none
UPLOAD_RELEASE_TAG=krita-mobile-studio-pc-builds

Automatic publication is paused for the current crash-fix session, following the
user's current AGENTS.md instruction to build locally without uploading APKs
unless explicitly requested. Existing release assets remain available.

On December 2, 2026 the user explicitly requested automatic public APK downloads
for editing on a Windows laptop while this PC builds. This supersedes the earlier
one-time-only upload pause for this dedicated release tag. Publish only after a
successful local build or verified unchanged-input reuse. Failed builds leave the
last successful APK available. Existing stable/preview release tags stay separate.

Set AUTO_UPLOAD_SUCCESSFUL_BUILDS=0 to stop automatic publishing. A local developer
can also use KRITA_PUBLISH_APK=0 for an individual build.
