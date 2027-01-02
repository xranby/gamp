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

import com.jogamp.nativewindow.AbstractGraphicsDevice;
import com.jogamp.nativewindow.NativeWindowException;
import com.jogamp.newt.event.KeyEvent;
import com.jogamp.newt.event.MouseEvent;
import com.jogamp.nativewindow.x11.X11GraphicsDevice;

import jogamp.nativewindow.x11.X11Util;
import jogamp.newt.DisplayImpl;

/**
 * NEWT on gamp: its windows and events are gamp's. To JOGL they are X11's, as SDL2 makes them. To be had with
 * -Dnewt.driver=jogamp.newt.driver.gamp
 */
public class DisplayDriver extends DisplayImpl {

    static {
        X11Util.initSingleton();
    }

    private final int[] events = new int[Gamp.FIELDS * 64];

    public DisplayDriver() {}

    @Override
    public String validateDisplayName(final String name, final long handle) { return X11Util.validateDisplayName(name, handle); }

    @Override
    protected void createNativeImpl() {
        final long[] handle = new long[1];
        final int kind = Gamp.start(name, handle);
        if( Gamp.X11 != kind ) {
            throw new NativeWindowException("gamp's windows are not X11's here, which this driver needs for now: SDL_VIDEODRIVER=x11 may help");
        }
        aDevice = new X11GraphicsDevice(handle[0], AbstractGraphicsDevice.DEFAULT_UNIT, false /* owner: SDL is */);
    }

    @Override
    protected void closeNativeImpl(final AbstractGraphicsDevice device) {
        device.close();
    }

    @Override
    protected void dispatchMessagesNative() {
        for( int n; ( n = Gamp.poll(events) ) > 0; ) {
            for( int i = 0; i < n; ++i ) {
                final int k = i * Gamp.FIELDS;
                final WindowDriver w;
                synchronized( Gamp.windows ) { w = Gamp.windows.get(events[k + 1]); }
                if( null != w ) {
                    dispatch(w, events[k], k + 2);
                }
            }
            if( n < events.length / Gamp.FIELDS ) { break; }
        }
    }

    private void dispatch(final WindowDriver w, final int kind, final int a) {
        final int[] e = events;
        switch( kind ) {
            case Gamp.RESIZED: case Gamp.MOVED: case Gamp.VISIBLE: case Gamp.FOCUS: case Gamp.REPAINT: case Gamp.CLOSE: case Gamp.MAXIMIZED:
                w.changed(kind, e[a], e[a + 1], e[a + 2], e[a + 3]);
                break;
            case KeyEvent.EVENT_KEY_PRESSED: case KeyEvent.EVENT_KEY_RELEASED:
                // gamp has NEWT's key codes
                w.sendKeyEvent((short) kind, e[a], (short) e[a + 1], (short) e[a + 1], 0 == e[a + 2] ? KeyEvent.NULL_CHAR : (char) e[a + 2]);
                break;
            case MouseEvent.EVENT_MOUSE_WHEEL_MOVED:
                w.mouse((short) kind, e[a], e[a + 1], e[a + 2], (short) 1, new float[] { Float.intBitsToFloat(e[a + 4]), Float.intBitsToFloat(e[a + 5]), 0f });
                break;
            default:
                w.mouse((short) kind, e[a], e[a + 1], e[a + 2], (short) e[a + 3], new float[3]);
        }
    }
}
