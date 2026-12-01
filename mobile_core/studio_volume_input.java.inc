    // Runs on Android's UI thread. Native commands are queued onto Qt.
    private final Handler tabletVolumeHandler = new Handler(Looper.getMainLooper());
    private Runnable tabletVolumeRepeat;
    private int tabletVolumeHeldKey = -1;
    private long tabletVolumeStart;
    private int tabletVolumeLongAction;
    private boolean tabletVolumeDidRepeat;
    private boolean tabletVolumeTemporary;

    private void cancelStudioVolume() {
        if (tabletVolumeRepeat != null) tabletVolumeHandler.removeCallbacks(tabletVolumeRepeat);
        tabletVolumeRepeat = null;
        if (tabletVolumeTemporary && haveLibsLoaded) JNIWrappers.volumeExecute(-1);
        tabletVolumeTemporary = false;
        tabletVolumeHeldKey = -1;
        tabletVolumeDidRepeat = false;
    }

    private void fireStudioVolumeHold() {
        if (tabletVolumeHeldKey == -1 || tabletVolumeLongAction == 0) return;
        tabletVolumeDidRepeat = true;
        tabletVolumeTemporary = tabletVolumeLongAction == 7 || tabletVolumeLongAction == 8 || tabletVolumeLongAction == 9 || tabletVolumeLongAction == 10;
        JNIWrappers.volumeExecute(tabletVolumeLongAction);
    }

    private boolean studioVolumeDown(final int keyCode, final KeyEvent event) {
        if (keyCode != KeyEvent.KEYCODE_VOLUME_DOWN && keyCode != KeyEvent.KEYCODE_VOLUME_UP) return false;
        if (!haveLibsLoaded || !JNIWrappers.volumeMappingEnabled()) return false;
        if (event.getRepeatCount() == 0) {
            cancelStudioVolume();
            tabletVolumeHeldKey = keyCode;
            tabletVolumeStart = event.getEventTime();
            tabletVolumeLongAction = JNIWrappers.volumeKeyAction(keyCode == KeyEvent.KEYCODE_VOLUME_UP, true);
            if (tabletVolumeLongAction != 0) {
                tabletVolumeRepeat = new Runnable() {
                    @Override public void run() {
                        if (tabletVolumeHeldKey != keyCode) return;
                        fireStudioVolumeHold();
                        if (tabletVolumeLongAction == 5 || tabletVolumeLongAction == 6)
                            tabletVolumeHandler.postDelayed(this, 90);
                    }
                };
                tabletVolumeHandler.postDelayed(tabletVolumeRepeat, JNIWrappers.volumeLongPressMs());
            }
        }
        return true;
    }

    private boolean studioVolumeUp(final int keyCode, final KeyEvent event) {
        if (keyCode != KeyEvent.KEYCODE_VOLUME_DOWN && keyCode != KeyEvent.KEYCODE_VOLUME_UP) return false;
        if (tabletVolumeHeldKey != keyCode) return haveLibsLoaded && JNIWrappers.volumeMappingEnabled();
        if (!event.isCanceled()) {
            // A busy UI thread may deliver key-up before its hold runnable.
            if (!tabletVolumeDidRepeat && event.getEventTime() - tabletVolumeStart >= JNIWrappers.volumeLongPressMs())
                fireStudioVolumeHold();
            if (!tabletVolumeDidRepeat) {
                int action = JNIWrappers.volumeKeyAction(keyCode == KeyEvent.KEYCODE_VOLUME_UP, false);
                if (action > 0 && action <= 6) JNIWrappers.volumeExecute(action);
            }
        }
        cancelStudioVolume();
        return true;
    }