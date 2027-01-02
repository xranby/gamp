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

import com.jogamp.nativewindow.util.Rectangle;
import com.jogamp.nativewindow.x11.X11GraphicsDevice;
import com.jogamp.nativewindow.x11.X11GraphicsScreen;
import com.jogamp.newt.MonitorDevice;
import com.jogamp.newt.MonitorMode;

import jogamp.newt.MonitorModeProps;
import jogamp.newt.ScreenImpl;

/** The monitors, in the mode that they are in */
public class ScreenDriver extends ScreenImpl {

    private static final int FIELDS = 7;

    public ScreenDriver() {}

    @Override
    protected void createNativeImpl() {
        aScreen = new X11GraphicsScreen((X11GraphicsDevice) getDisplay().getGraphicsDevice(), screen_idx);
    }

    @Override
    protected void closeNativeImpl() {}

    @Override
    protected int validateScreenIndex(final int idx) { return 0; }

    private int[] monitors() {
        final int[][] r = { null };
        ((DisplayDriver) getDisplay()).runOnEDTIfAvail(true, new Runnable() { @Override public void run() { r[0] = Gamp.monitors(); } });
        return r[0];
    }

    @Override
    protected void collectNativeMonitorModesAndDevicesImpl(final MonitorModeProps.Cache cache) {
        final int[] m = monitors();
        for( int n = 0; n < m.length / FIELDS; ++n ) {
            final int k = n * FIELDS, x = m[k], y = m[k + 1], w = m[k + 2], h = m[k + 3];
            final MonitorMode mode = MonitorModeProps.streamInMonitorMode(null, cache, new int[] {
                    MonitorModeProps.NUM_MONITOR_MODE_PROPERTIES_ALL, w, h, MonitorDevice.DEFAULT_MODE_BPP, m[k + 4], 0, n, 0 }, 0);
            final int[] props = new int[MonitorModeProps.MIN_MONITOR_DEVICE_PROPERTIES - 1 - MonitorModeProps.NUM_MONITOR_MODE_PROPERTIES];
            final int[] values = { props.length, n, 0, 0 == n ? 1 : 0, m[k + 5], m[k + 6], x, y, w, h, x, y, w, h };
            System.arraycopy(values, 0, props, 0, values.length);
            MonitorModeProps.streamInMonitorDevice(cache, this, n, null, mode, null, false, cache.monitorModes, props, 0, null);
        }
    }

    @Override
    protected MonitorMode queryCurrentMonitorModeImpl(final MonitorDevice monitor) {
        return monitor.getSupportedModes().get(0);
    }

    @Override
    protected boolean setCurrentMonitorModeImpl(final MonitorDevice monitor, final MonitorMode mode) { return false; }

    @Override
    protected void calcVirtualScreenOriginAndSize(final Rectangle viewport, final Rectangle viewportInWindowUnits) {
        final int[] m = monitors();
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        for( int k = 0; k < m.length; k += FIELDS ) {
            x0 = 0 == k ? m[k] : Math.min(x0, m[k]);
            y0 = 0 == k ? m[k + 1] : Math.min(y0, m[k + 1]);
            x1 = Math.max(x1, m[k] + m[k + 2]);
            y1 = Math.max(y1, m[k + 1] + m[k + 3]);
        }
        viewport.set(x0, y0, x1 - x0, y1 - y0);
        viewportInWindowUnits.set(viewport);
    }
}
