// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

package dev.openrac.launcher;

import android.app.Activity;
import android.app.AlertDialog;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Parcel;
import android.os.ResultReceiver;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;

/** Asks the player in the game's window, which is in front, for the process of LauncherLink. */
@SuppressWarnings("deprecation")
public final class GamePrompt {
    private static final String RECEIVER = "receiver";
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    private static final int TIMEOUT_MS = 60000;

    private GamePrompt() {}

    /** Asks through the game's `window` and waits for the answer. Not for the main thread. */
    static boolean ask(ResultReceiver window, String server) {
        if (window == null || !server.matches("[A-F0-9]{8}")) return false;
        CountDownLatch answered = new CountDownLatch(1);
        AtomicBoolean yes = new AtomicBoolean();
        Bundle request = new Bundle();
        request.putString("server", server);
        request.putParcelable(RECEIVER, plain(new ResultReceiver(MAIN) {
            @Override
            protected void onReceiveResult(int code, Bundle data) {
                yes.set(code == Activity.RESULT_OK);
                answered.countDown();
            }
        }));
        window.send(0, request);
        try {
            return answered.await(TIMEOUT_MS, TimeUnit.MILLISECONDS) && yes.get();
        } catch (InterruptedException e) {
            return false;
        }
    }

    /** What the other process asks through: a dialog over the game. */
    public static ResultReceiver window(Activity activity) {
        ResultReceiver receiver = new ResultReceiver(MAIN) {
            @Override
            protected void onReceiveResult(int code, Bundle request) {
                ResultReceiver answer = request.getParcelable(RECEIVER);
                String server = request.getString("server", "");
                if (answer == null || !server.matches("[A-F0-9]{8}")) return;
                if (activity.isFinishing() || activity.isDestroyed()) {
                    answer.send(Activity.RESULT_CANCELED, null);
                    return;
                }
                boolean[] approved = {false};
                AlertDialog dialog = new AlertDialog.Builder(activity)
                        .setTitle("Online play")
                        .setMessage("You're already playing on server " + server
                                + ". Close that game? If you choose Yes, join this server again"
                                + " within a minute.")
                        .setNegativeButton("No", null)
                        .setPositiveButton("Yes", (d, which) -> approved[0] = true)
                        .create();
                dialog.setOnDismissListener(d -> answer.send(
                        approved[0] ? Activity.RESULT_OK : Activity.RESULT_CANCELED, null));
                dialog.show();
                dialog.getButton(AlertDialog.BUTTON_NEGATIVE).requestFocus();
                MAIN.postDelayed(dialog::dismiss, TIMEOUT_MS);
            }
        };
        return plain(receiver);
    }

    /** Another process can read only the framework's own class, not one made here. */
    private static ResultReceiver plain(ResultReceiver receiver) {
        Parcel parcel = Parcel.obtain();
        receiver.writeToParcel(parcel, 0);
        parcel.setDataPosition(0);
        ResultReceiver copy = ResultReceiver.CREATOR.createFromParcel(parcel);
        parcel.recycle();
        return copy;
    }
}
