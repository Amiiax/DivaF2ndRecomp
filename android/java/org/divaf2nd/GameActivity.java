package org.divaf2nd;

import android.os.Bundle;
import java.io.File;
import org.libsdl.app.SDLActivity;

/** The game's window. port/main.cpp starts in libmain.so, on SDL's thread. */
public class GameActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "c++_shared", "SDL2", "main" };
    }

    /** The game's files, saves and settings: Android/media/org.divaf2nd, which file managers and a PC can open. */
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (mBrokenLibraries) return;   // SDL says so on the screen
        File home = getExternalMediaDirs()[0];
        try { new File(home, ".nomedia").createNewFile(); } catch (java.io.IOException e) { }   // not for the photo gallery
        nativeSetenv("DIVA_HOME", home.getPath());
    }

    /** SDL would let the screen turn upright, over the manifest's sensorLandscape. */
    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) { }

    /** The game starts once per process: the next start needs a new one. */
    @Override
    protected void onDestroy() {
        super.onDestroy();
        System.exit(0);
    }
}
