// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

package dev.openrac.launcher;

import android.app.Service;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.os.Binder;
import android.os.IBinder;
import android.os.ResultReceiver;
import android.system.Os;
import android.util.Log;

import java.util.Map;

/**
 * Keeps the player's profile for the game, in a process of its own (":player" in the manifest,
 * src/player_service.rs). Android can end or freeze the launcher behind the game. The game binds
 * this one, so it runs as long as the game, needs no notification, and starts again if it ends.
 */
public final class LauncherLink extends Service {
    private static final String TAG = "OpenRAC";
    private static final String SOCKET = "socket";
    private static final String GAME = "game";

    /** The game's window, for a question to the player. */
    private static volatile ResultReceiver game;

    /** Answers the game's requests on `socket` (player_service.rs). */
    private static native void serve(String socket);

    @Override
    @SuppressWarnings("deprecation")
    public IBinder onBind(Intent intent) {
        game = intent.getParcelableExtra(GAME);
        try {
            Map<String, String> environment = OpenracSetup.INSTANCE.environment(this);
            for (Map.Entry<String, String> entry : environment.entrySet()) {
                Os.setenv(entry.getKey(), entry.getValue(), true);
            }
            System.loadLibrary("openrac_launcher_lib");
            serve(intent.getStringExtra(SOCKET));
        } catch (Exception | LinkageError e) {
            // The game then offers guest play.
            Log.e(TAG, "no profile for the game: " + e);
        }
        return new Binder();
    }

    /** Called from native code: seals or opens the profile's key. Null when it cannot. */
    static byte[] vault(boolean seal, byte[] data) {
        try {
            return PlayerVault.INSTANCE.crypt(seal, data);
        } catch (Exception e) {
            Log.w(TAG, "the key store does not answer: " + e);
            return null;
        }
    }

    /** Called from native code: whether the player closes the game they left on `server`. */
    static boolean ask(String server) {
        return GamePrompt.ask(game, server);
    }

    /**
     * Starts the profile's process for the game's `window` and binds it. The caller unbinds what
     * this returns, null for a game that has no online play (`socket` is null).
     */
    public static ServiceConnection hold(Context window, String socket, ResultReceiver prompt) {
        if (socket == null) return null;
        ServiceConnection link = new ServiceConnection() {
            @Override
            public void onServiceConnected(ComponentName name, IBinder service) {
                Log.i(TAG, "the player's profile is bound to the game");
            }

            @Override
            public void onServiceDisconnected(ComponentName name) {
                Log.w(TAG, "the player's profile ended, Android starts it again");
            }
        };
        Intent intent = new Intent(window, LauncherLink.class);
        intent.putExtra(SOCKET, socket).putExtra(GAME, prompt);
        if (!window.bindService(intent, link, Context.BIND_AUTO_CREATE | Context.BIND_IMPORTANT)) {
            Log.w(TAG, "cannot start the player's profile");
        }
        return link;
    }
}
