# NEWT on gamp

A driver for [NEWT](https://jogamp.org/jogl/doc/NEWT-Overview.html), JogAmp's own window toolkit, whose windows, keys and pointer are gamp's, and so
SDL2's. JOGL draws to them as to others: for now they are X11's, and GLX and EGL, desktop OpenGL and OpenGL ES work as with NEWT's own driver.

It is small, as gamp has NEWT's event numbers and key codes: both are by Sven Göthel. `newt_gamp.cpp` makes windows by `gamp::wt::Window`, and keeps what
its listeners hear until NEWT's thread asks for it.

    scripts/build-jogamp-ftlc.sh                    # JogAmp, compiled by ftlc, and this, to dist/jogamp-ftlc
    java -Dnewt.driver=jogamp.newt.driver.gamp -Djava.library.path=dist/jogamp-ftlc -cp "dist/jogamp-ftlc/*" \
         com.jogamp.opengl.demos.es2.GearsES2

`newt.driver` is a property that `jogl-newt.driver.patch` adds to NEWT: it names the package of its driver, while JOGL is still told what
the windows really are. Without the patch the property does nothing, and NEWT takes its own driver without a word.

JogAmp has 107 test classes for NEWT that need no AWT or SWT. On an invisible X server (Xvfb, software rendering) on 1 January 2027 each that passed with NEWT's
own driver passed with this one, too. (`TestX11DefaultDisplay` opens the display `:0.0` whatever `DISPLAY` says: that is the real one, unless it is run
where only another can be reached.)

Not there yet: Wayland and the console, modes of a monitor other than the one it is in, and icons for the pointer.
