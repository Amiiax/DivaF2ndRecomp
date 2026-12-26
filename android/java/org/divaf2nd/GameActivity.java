package org.divaf2nd;

import org.libsdl.app.SDLActivity;

/** The game's window. port/main.cpp starts in libmain.so, on SDL's thread. */
public class GameActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "c++_shared", "SDL2", "main" };
    }

    /** The game starts once per process: the next start needs a new one. */
    @Override
    protected void onDestroy() {
        super.onDestroy();
        System.exit(0);
    }
}
