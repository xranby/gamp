/*
 * Author: Xerxes Rånby
 * Copyright © 2027 Xerxes Rånby
 *
 * SPDX-License-Identifier: MIT
 *
 * This Source Code Form is subject to the terms of the MIT License
 * If a copy of the MIT was not distributed with this file,
 * you can obtain one at https://opensource.org/license/mit/.
 */
package jogamp.newt.driver.gamp;

import java.util.HashMap;

/** gamp's side: see newt_gamp.cpp. All but the last two are called by the thread of NEWT's display. */
final class Gamp {
    static {
        System.loadLibrary("newt_gamp");
    }
    private Gamp() {}

    static final int X11 = 1, WAYLAND = 2, OTHER = 0;
    /** What {@link #poll} gives for each event, besides NEWT's own numbers: FIELDS values, of which the first two are the kind and the window */
    static final int FIELDS = 10, RESIZED = 1, MOVED = 2, CLOSE = 3, FOCUS = 4, REPAINT = 5, VISIBLE = 6, MAXIMIZED = 7;

    /** @return X11, WAYLAND or OTHER, and in handle[0] the display's own handle; or throws */
    static native int start(String display, long[] handle);
    /** x, y, width, height, refresh in 100 Hz, and mm width and height of each monitor */
    static native int[] monitors();
    /** @return its number, which events have. visual: the one that X11 is to take, or 0 */
    static native int create(String title, int x, int y, int width, int height, int flags, int visual, boolean placed, long parent);
    static native void destroy(int window);
    /** The native window's handle, for EGL */
    static native long handle(int window);
    /** x, y, width, height, and the borders left, right, top, bottom */
    static native void bounds(int window, int[] into);
    static native void reconfigure(int window, int x, int y, int width, int height, int flags, long parent);
    static native void title(int window, String title);
    static native void focus(int window);
    static native boolean pointer(int window, boolean visible);
    static native boolean confine(int window, boolean confined);
    static native void warp(int window, int x, int y);
    static native int poll(int[] into);

    /** The windows there are, by number */
    static final HashMap<Integer, WindowDriver> windows = new HashMap<>();
}
