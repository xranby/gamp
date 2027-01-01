/*
 * Author: Xerxes Rånby
 * Copyright Gothel Software e.K.
 *
 * SPDX-License-Identifier: MIT
 *
 * This Source Code Form is subject to the terms of the MIT License
 * If a copy of the MIT was not distributed with this file,
 * you can obtain one at https://opensource.org/license/mit/.
 */
#ifndef GAMP_CONSOLE_HPP_
#define GAMP_CONSOLE_HPP_

/**
 * Keyboard, mouse, touchpad and touchscreen on a Linux console, i.e. without X11 or Wayland.
 *
 * There SDL opens the input devices by itself, which only root and the group `input` may.
 * For anybody else who has logged in on the console, systemd's logind hands them out, as it does to
 * a Wayland compositor. This asks for them, and posts what they tell as SDL events.
 */
namespace gamp::console {
    /** To be called before SDL's video is initialized, which takes the console's keyboard mapping away. */
    void prepare() noexcept;
    /** To be called after SDL's video is initialized. */
    void open() noexcept;
    /** Posts the pending input as SDL events. */
    void poll() noexcept;
    void close() noexcept;
    /**
     * To be called before a buffer swap, by any thread. False if another console is seen, and the display is not ours:
     * then it has waited a little, and there must be no swap. Otherwise swapped() is to follow.
     */
    bool may_swap() noexcept;
    void swapped() noexcept;
}

#endif /* GAMP_CONSOLE_HPP_ */
