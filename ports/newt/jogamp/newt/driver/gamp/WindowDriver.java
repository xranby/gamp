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

import com.jogamp.nativewindow.AbstractGraphicsConfiguration;
import com.jogamp.nativewindow.AbstractGraphicsDevice;
import com.jogamp.nativewindow.GraphicsConfigurationFactory;
import com.jogamp.nativewindow.NativeWindowException;
import com.jogamp.nativewindow.VisualIDHolder;
import com.jogamp.nativewindow.VisualIDHolder.VIDType;
import com.jogamp.nativewindow.util.Point;
import com.jogamp.nativewindow.x11.X11GraphicsDevice;
import com.jogamp.nativewindow.x11.X11GraphicsScreen;

import jogamp.nativewindow.x11.X11Util;
import jogamp.newt.WindowImpl;

/** One of gamp's windows */
public class WindowDriver extends WindowImpl {

    private volatile int window;       // gamp's number of it
    private X11GraphicsDevice renderDevice;  // a connection of its own for JOGL, as NEWT's own driver has
    private boolean placed;            // it was asked to be somewhere

    public WindowDriver() {}

    @Override
    protected void createNativeImpl(final boolean[] positionModified) {
        final AbstractGraphicsDevice device = getScreen().getDisplay().getGraphicsDevice();
        final long handle = X11Util.openDisplay(device.getConnection());
        if( 0 == handle ) {
            throw new NativeWindowException("Error creating display(GfxCfg/Render): "+device.getConnection());
        }
        renderDevice = new X11GraphicsDevice(handle, AbstractGraphicsDevice.DEFAULT_UNIT, true /* owner */);
        final AbstractGraphicsConfiguration config = GraphicsConfigurationFactory.getFactory(device, capsRequested).chooseGraphicsConfiguration(
                capsRequested, capsRequested, capabilitiesChooser, new X11GraphicsScreen(renderDevice, getScreenIndex()), VisualIDHolder.VID_UNDEFINED);
        if( null == config ) {
            throw new NativeWindowException("Error choosing GraphicsConfiguration creating window: "+this);
        }
        final int visual = config.getVisualID(VIDType.NATIVE);
        if( VisualIDHolder.VID_UNDEFINED == visual ) {
            throw new NativeWindowException("Chosen Configuration w/o native visual ID: "+config);
        }
        setGraphicsConfiguration(config);
        final int flags = getReconfigureMask(0, true) & STATE_MASK_CREATENATIVE;
        placed = 0 == ( flags & STATE_MASK_AUTOPOSITION );
        window = Gamp.create(getTitle(), getX(), getY(), getWidth(), getHeight(), flags, visual, placed, getParentWindowHandle());
        if( 0 == window ) {
            throw new NativeWindowException("gamp could not make a window");
        }
        setWindowHandle(Gamp.handle(window));
        synchronized( Gamp.windows ) { Gamp.windows.put(window, this); }
        tell(true);
        visibleChanged(0 != ( flags & STATE_MASK_VISIBLE ));
    }

    /** NEWT hears where the window is, and how large */
    private void tell(final boolean force) {
        final int[] b = new int[8];
        Gamp.bounds(window, b);
        insetsChanged(true, b[4], b[5], b[6], b[7]);
        positionChanged(false, true, b[0], b[1]);
        sizeChanged(false, true, b[2], b[3], force);
    }

    @Override
    protected void closeNativeImpl() {
        final int w = window;
        window = 0;
        synchronized( Gamp.windows ) { Gamp.windows.remove(w); }
        setWindowHandle(0);
        if( 0 != w ) {
            Gamp.destroy(w);
        }
        if( null != renderDevice ) {
            renderDevice.close();
            renderDevice = null;
        }
    }

    /** What the window tells by itself: see Gamp */
    void changed(final int kind, final int a, final int b, final int c, final int d) {
        if( 0 == window ) { return; }
        switch( kind ) {
            case Gamp.RESIZED: sizeChanged(false, true, a, b, false); break;
            case Gamp.MOVED: tell(false); break;
            case Gamp.FOCUS: focusChanged(false, 0 != a); break;
            case Gamp.VISIBLE: visibleChanged(0 != a); break;
            case Gamp.MAXIMIZED: maximizedChanged(0 != a, 0 != a); break;
            case Gamp.REPAINT: windowRepaint(false, 0, 0, getSurfaceWidth(), getSurfaceHeight()); break;
            case Gamp.CLOSE: windowDestroyNotify(false); break;
            default:
        }
    }

    void mouse(final short type, final int modifiers, final int x, final int y, final short button, final float[] rotation) {
        doMouseEvent(false, false, type, modifiers, x, y, button, rotation, 1f);
    }

    @Override
    protected void requestFocusImpl(final boolean force) { Gamp.focus(window); }

    @Override
    protected int getSupportedReconfigMaskImpl() {
        return minimumReconfigStateMask | STATE_MASK_CHILDWIN | STATE_MASK_UNDECORATED | STATE_MASK_ALWAYSONTOP | STATE_MASK_RESIZABLE | STATE_MASK_REPOSITIONABLE |
               STATE_MASK_MAXIMIZED_VERT | STATE_MASK_MAXIMIZED_HORZ | STATE_MASK_FULLSCREEN | STATE_MASK_POINTERVISIBLE | STATE_MASK_POINTERCONFINED;
    }

    @Override
    protected boolean reconfigureWindowImpl(final int x, final int y, final int width, final int height, final int flags) {
        if( 0 == window ) { return false; }
        Gamp.reconfigure(window, x, y, width, height, flags, getParentWindowHandle());
        tell(false);
        if( 0 != ( CHANGE_MASK_VISIBILITY & flags ) ) {
            visibleChanged(0 != ( STATE_MASK_VISIBLE & flags ));
        }
        return true;
    }

    @Override
    protected void setTitleImpl(final String title) { Gamp.title(window, title); }

    @Override
    protected Point getLocationOnScreenImpl(final int x, final int y) { return new Point(getX() + x, getY() + y); }

    @Override
    protected boolean setPointerVisibleImpl(final boolean visible) { return Gamp.pointer(window, visible); }

    @Override
    protected boolean confinePointerImpl(final boolean confine) { return Gamp.confine(window, confine); }

    @Override
    protected void warpPointerImpl(final int x, final int y) { Gamp.warp(window, x, y); }
}
