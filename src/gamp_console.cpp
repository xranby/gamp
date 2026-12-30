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
#include "gamp_console.hpp"

#if defined(__linux__) && !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <SDL2/SDL.h>
// Only KMSDRM's part is used, and X11's headers need not be there. The size of SDL_SysWMinfo is the same.
#undef SDL_VIDEO_DRIVER_X11
#include <SDL2/SDL_syswm.h>

namespace {

//
// logind, by libsystemd if it is there
//

struct sd_bus;
struct sd_bus_message;
struct sd_bus_error { const char* name; const char* message; int need_free; };

class Logind {
    typedef int (*open_t)(sd_bus**);
    typedef int (*call_t)(sd_bus*, const char*, const char*, const char*, const char*, sd_bus_error*, sd_bus_message**, const char*, ...);
    typedef int (*read_t)(sd_bus_message*, const char*, ...);
    typedef int (*process_t)(sd_bus*, sd_bus_message**);
    typedef void* (*unref_msg_t)(sd_bus_message*);
    typedef void* (*unref_bus_t)(sd_bus*);
    typedef void (*free_error_t)(sd_bus_error*);

    void* m_lib = nullptr;
    sd_bus* m_bus = nullptr;
    std::string m_session;
    open_t m_open = nullptr;
    call_t m_call = nullptr;
    read_t m_read = nullptr;
    process_t m_process = nullptr;
    unref_msg_t m_unref_msg = nullptr;
    unref_bus_t m_unref_bus = nullptr;
    free_error_t m_free_error = nullptr;

    static constexpr const char* service = "org.freedesktop.login1";
    static constexpr const char* manager_path = "/org/freedesktop/login1";
    static constexpr const char* manager = "org.freedesktop.login1.Manager";
    static constexpr const char* session = "org.freedesktop.login1.Session";

    template <typename T> bool load(T& f, const char* name) {
        f = reinterpret_cast<T>(SDL_LoadFunction(m_lib, name)); // NOLINT
        return nullptr != f;
    }
    bool failed(const char* what, int r, sd_bus_error& e) {
        fprintf(stderr, "gamp: no input from logind, %s: %s\n", what, e.message ? e.message : strerror(-r));
        m_free_error(&e);
        return false;
    }

  public:
    bool open() {
        m_lib = SDL_LoadObject("libsystemd.so.0");
        if( !m_lib ) {
            return false;
        }
        if( !load(m_open, "sd_bus_open_system") || !load(m_call, "sd_bus_call_method") || !load(m_read, "sd_bus_message_read") ||
            !load(m_process, "sd_bus_process") || !load(m_unref_msg, "sd_bus_message_unref") ||
            !load(m_unref_bus, "sd_bus_flush_close_unref") || !load(m_free_error, "sd_bus_error_free") || m_open(&m_bus) < 0 ) {
            return false;
        }
        sd_bus_error e{};
        sd_bus_message* reply = nullptr;
        const char* id = getenv("XDG_SESSION_ID");
        int r = id && *id ? m_call(m_bus, service, manager_path, manager, "GetSession", &e, &reply, "s", id)
                          : m_call(m_bus, service, manager_path, manager, "GetSessionByPID", &e, &reply, "u", 0U);
        const char* path = nullptr;
        if( r < 0 || m_read(reply, "o", &path) < 0 || !path ) {
            return failed("its session", r, e);
        }
        m_session = path;
        m_unref_msg(reply);
        reply = nullptr;
        r = m_call(m_bus, service, m_session.c_str(), session, "TakeControl", &e, &reply, "b", 0);
        if( r < 0 ) {
            m_session.clear();
            return failed("control of the session", r, e);
        }
        m_unref_msg(reply);
        return true;
    }
    bool isOpen() const noexcept { return !m_session.empty(); }

    /** A device's file descriptor, or -1. */
    int take(dev_t dev) {
        if( !isOpen() ) {
            return -1;
        }
        sd_bus_error e{};
        sd_bus_message* reply = nullptr;
        const int r = m_call(m_bus, service, m_session.c_str(), session, "TakeDevice", &e, &reply, "uu",
                             (unsigned)major(dev), (unsigned)minor(dev));
        if( r < 0 ) {
            m_free_error(&e);
            return -1;
        }
        int theirs = -1, inactive = 0, fd = -1;
        if( m_read(reply, "hb", &theirs, &inactive) >= 0 && !inactive ) {
            fd = fcntl(theirs, F_DUPFD_CLOEXEC, 3);
        }
        m_unref_msg(reply);
        if( fd < 0 ) {
            release(dev);
        }
        return fd;
    }
    void release(dev_t dev) {
        if( !isOpen() ) {
            return;
        }
        sd_bus_error e{};
        sd_bus_message* reply = nullptr;
        if( m_call(m_bus, service, m_session.c_str(), session, "ReleaseDevice", &e, &reply, "uu",
                   (unsigned)major(dev), (unsigned)minor(dev)) >= 0 ) {
            m_unref_msg(reply);
        }
        m_free_error(&e);
    }
    /** Asks for another console to be seen. */
    bool switchTo(unsigned vt) {
        if( !isOpen() ) {
            return false;
        }
        sd_bus_error e{};
        sd_bus_message* reply = nullptr;
        // Only the first seat has consoles.
        const int r = m_call(m_bus, service, "/org/freedesktop/login1/seat/seat0", "org.freedesktop.login1.Seat", "SwitchTo",
                             &e, &reply, "u", vt);
        if( r < 0 ) {
            fprintf(stderr, "gamp: no switch to console %u: %s\n", vt, e.message ? e.message : strerror(-r));
            m_free_error(&e);
            return false;
        }
        m_unref_msg(reply);
        return true;
    }
    /** Signals are not used, a device that was taken away tells by itself. They only must not pile up. */
    void drain() {
        while( m_bus && m_process(m_bus, nullptr) > 0 ) { }
    }
    void close() {
        // logind gives the console and its keyboard back as well
        if( m_bus && m_unref_bus ) {
            m_unref_bus(m_bus);
        }
        m_bus = nullptr;
        m_session.clear();
    }
};

//
// The console's keyboard mapping
//

// Of linux/kd.h and linux/keyboard.h, which not every compiler here comes with in full
constexpr unsigned long get_entry = 0x4B46, get_compositions = 0x4BFA;  // KDGKBENT, KDGKBDIACRUC
struct KeyEntry { unsigned char table, index; unsigned short value; };
struct Composition { unsigned int accent, base, result; };
struct Compositions { unsigned int count; Composition all[256]; };
constexpr unsigned type_latin = 0, type_pad = 3, type_dead = 4, type_letter = 11, type_dead2 = 13, type_last = 14;
constexpr unsigned hole = 0x200, no_such_map = 0x27f;
// The keypad's keys after the ten digits: plus minus star slash enter comma dot
constexpr const char pad[] = "0123456789+-*/\0,.";

class Keymap {
    static constexpr int tables = 4;  // shift: 1, altgr: 2
    uint16_t m_key[tables][256] = {};
    struct Compose { uint32_t accent, base, result; };
    std::vector<Compose> m_compose;
    uint32_t m_accent = 0;
    bool m_valid = false;

  public:
    void load() noexcept {
        const int tty = ::open("/dev/tty", O_RDONLY | O_NOCTTY | O_CLOEXEC);
        if( tty < 0 ) {
            return;
        }
        for(int t = 0; t < tables; ++t) {
            for(int k = 0; k < 256; ++k) {
                KeyEntry e{};
                e.table = (unsigned char)t;
                e.index = (unsigned char)k;
                if( ioctl(tty, get_entry, &e) == 0 ) {
                    m_key[t][k] = e.value;
                    m_valid = m_valid || ( k == KEY_A && e.value != hole && e.value != no_such_map );
                }
            }
        }
        Compositions d{};
        if( ioctl(tty, get_compositions, &d) == 0 ) {
            for(unsigned i = 0; i < d.count && i < 256; ++i) {
                m_compose.push_back({d.all[i].accent, d.all[i].base, d.all[i].result});
            }
        }
        ::close(tty);
    }

    /** The character a key gives, or 0. */
    uint32_t character(int key, bool shift, bool altgr, bool caps) noexcept {
        if( key < 0 || key > 255 ) {
            return 0;
        }
        if( !m_valid ) {
            return us(key, shift, caps);
        }
        const uint16_t v = m_key[(shift ? 1 : 0) + (altgr ? 2 : 0)][key];
        const unsigned type = v >> 8U, val = v & 0xffU;
        uint32_t c = 0;
        if( type > type_last ) {
            c = v ^ 0xf000U;  // as unicode
        } else if( type_letter == type ) {
            c = caps ? m_key[(shift ? 0 : 1) + (altgr ? 2 : 0)][key] & 0xffU : val;
        } else if( type_latin == type ) {
            c = val;
        } else if( type_pad == type ) {
            c = val < sizeof(pad) - 1 ? (unsigned char)pad[val] : 0;
        } else if( type_dead == type ) {
            static const char accents[] = "`'^~\",_U.*=cki#o!?+-)(:n;$@";
            m_accent = val < sizeof(accents) - 1 ? (unsigned char)accents[val] : 0;
            return 0;
        } else if( type_dead2 == type ) {
            m_accent = val;
            return 0;
        }
        if( c < 0x20 || 0x7f == c ) {
            return 0;
        }
        if( m_accent ) {
            const uint32_t accent = m_accent;
            m_accent = 0;
            for(const Compose& m : m_compose) {
                if( m.accent == accent && m.base == c ) {
                    return m.result;
                }
            }
            if( ' ' == c ) {
                return accent;
            }
        }
        return c;
    }

  private:
    static uint32_t us(int key, bool shift, bool caps) noexcept {
        static const char low[] = "\0\0001234567890-=\0\0qwertyuiop[]\0\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
        static const char high[] = "\0\0!@#$%^&*()_+\0\0QWERTYUIOP{}\0\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";
        if( key >= (int)sizeof(low) ) {
            return 0;
        }
        const char c = low[key];
        return (unsigned char)( ( c >= 'a' && c <= 'z' ? shift != caps : shift ) ? high[key] : c );
    }
};

SDL_Scancode to_scancode(int key) noexcept {
    // Linux' KEY_ESC (1) .. KEY_KPDOT (83)
    static const SDL_Scancode first[] = {
        SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_ESCAPE, SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4, SDL_SCANCODE_5,
        SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0, SDL_SCANCODE_MINUS, SDL_SCANCODE_EQUALS,
        SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_TAB, SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E, SDL_SCANCODE_R, SDL_SCANCODE_T,
        SDL_SCANCODE_Y, SDL_SCANCODE_U, SDL_SCANCODE_I, SDL_SCANCODE_O, SDL_SCANCODE_P, SDL_SCANCODE_LEFTBRACKET,
        SDL_SCANCODE_RIGHTBRACKET, SDL_SCANCODE_RETURN, SDL_SCANCODE_LCTRL, SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D,
        SDL_SCANCODE_F, SDL_SCANCODE_G, SDL_SCANCODE_H, SDL_SCANCODE_J, SDL_SCANCODE_K, SDL_SCANCODE_L, SDL_SCANCODE_SEMICOLON,
        SDL_SCANCODE_APOSTROPHE, SDL_SCANCODE_GRAVE, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_BACKSLASH, SDL_SCANCODE_Z, SDL_SCANCODE_X,
        SDL_SCANCODE_C, SDL_SCANCODE_V, SDL_SCANCODE_B, SDL_SCANCODE_N, SDL_SCANCODE_M, SDL_SCANCODE_COMMA, SDL_SCANCODE_PERIOD,
        SDL_SCANCODE_SLASH, SDL_SCANCODE_RSHIFT, SDL_SCANCODE_KP_MULTIPLY, SDL_SCANCODE_LALT, SDL_SCANCODE_SPACE,
        SDL_SCANCODE_CAPSLOCK, SDL_SCANCODE_F1, SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_F4, SDL_SCANCODE_F5, SDL_SCANCODE_F6,
        SDL_SCANCODE_F7, SDL_SCANCODE_F8, SDL_SCANCODE_F9, SDL_SCANCODE_F10, SDL_SCANCODE_NUMLOCKCLEAR, SDL_SCANCODE_SCROLLLOCK,
        SDL_SCANCODE_KP_7, SDL_SCANCODE_KP_8, SDL_SCANCODE_KP_9, SDL_SCANCODE_KP_MINUS, SDL_SCANCODE_KP_4, SDL_SCANCODE_KP_5,
        SDL_SCANCODE_KP_6, SDL_SCANCODE_KP_PLUS, SDL_SCANCODE_KP_1, SDL_SCANCODE_KP_2, SDL_SCANCODE_KP_3, SDL_SCANCODE_KP_0,
        SDL_SCANCODE_KP_PERIOD
    };
    if( 0 <= key && key < (int)( sizeof(first) / sizeof(first[0]) ) ) {
        return first[key];
    }
    if( KEY_F13 <= key && key <= KEY_F24 ) {
        return SDL_Scancode(SDL_SCANCODE_F13 + (key - KEY_F13));
    }
    switch( key ) {
        case KEY_102ND: return SDL_SCANCODE_NONUSBACKSLASH;
        case KEY_F11: return SDL_SCANCODE_F11;
        case KEY_F12: return SDL_SCANCODE_F12;
        case KEY_KPENTER: return SDL_SCANCODE_KP_ENTER;
        case KEY_RIGHTCTRL: return SDL_SCANCODE_RCTRL;
        case KEY_KPSLASH: return SDL_SCANCODE_KP_DIVIDE;
        case KEY_SYSRQ: return SDL_SCANCODE_PRINTSCREEN;
        case KEY_RIGHTALT: return SDL_SCANCODE_RALT;
        case KEY_HOME: return SDL_SCANCODE_HOME;
        case KEY_UP: return SDL_SCANCODE_UP;
        case KEY_PAGEUP: return SDL_SCANCODE_PAGEUP;
        case KEY_LEFT: return SDL_SCANCODE_LEFT;
        case KEY_RIGHT: return SDL_SCANCODE_RIGHT;
        case KEY_END: return SDL_SCANCODE_END;
        case KEY_DOWN: return SDL_SCANCODE_DOWN;
        case KEY_PAGEDOWN: return SDL_SCANCODE_PAGEDOWN;
        case KEY_INSERT: return SDL_SCANCODE_INSERT;
        case KEY_DELETE: return SDL_SCANCODE_DELETE;
        case KEY_PAUSE: return SDL_SCANCODE_PAUSE;
        case KEY_LEFTMETA: return SDL_SCANCODE_LGUI;
        case KEY_RIGHTMETA: return SDL_SCANCODE_RGUI;
        case KEY_COMPOSE: return SDL_SCANCODE_APPLICATION;
        default: return SDL_SCANCODE_UNKNOWN;
    }
}

//
// The display, which SDL has opened, and which is lent to other consoles
//

// Of drm/drm.h and drm/drm_mode.h, which not every compiler here comes with
struct DrmMode { uint32_t clock; uint16_t sizes[10]; uint32_t refresh, flags, type; char name[32]; };
struct DrmCrtc { uint64_t connectors; uint32_t connector_count, id, fb, x, y, gamma_size, mode_valid; DrmMode mode; };
struct DrmResources { uint64_t fbs, crtcs, connectors, encoders; uint32_t fb_count, crtc_count, connector_count, encoder_count, limits[4]; };
struct DrmConnector {
    uint64_t encoders, modes, props, prop_values;
    uint32_t mode_count, prop_count, encoder_count, encoder, id, type, type_id, connection, width, height, subpixel, pad;
};
struct DrmEncoder { uint32_t id, type, crtc, possible_crtcs, possible_clones; };
static_assert(sizeof(DrmMode) == 68 && sizeof(DrmCrtc) == 104 && sizeof(DrmResources) == 64 && sizeof(DrmConnector) == 80 &&
              sizeof(DrmEncoder) == 20);
constexpr unsigned long drm_set_master = _IO('d', 0x1e), drm_drop_master = _IO('d', 0x1f);
constexpr unsigned long drm_resources = _IOWR('d', 0xA0, DrmResources), drm_get_crtc = _IOWR('d', 0xA1, DrmCrtc),
                        drm_set_crtc = _IOWR('d', 0xA2, DrmCrtc), drm_encoder = _IOWR('d', 0xA6, DrmEncoder),
                        drm_connector = _IOWR('d', 0xA7, DrmConnector);

class Display {
    struct Shown { DrmCrtc crtc; std::vector<uint32_t> connectors; };
    int m_fd = -1;
    std::vector<Shown> m_shown;

    static int call(int fd, unsigned long what, void* arg) noexcept {
        int r;
        do {
            r = ioctl(fd, what, arg);
        } while( r < 0 && ( EINTR == errno || EAGAIN == errno ) );
        return r;
    }

    /** Notes what is shown where. */
    void note() {
        m_shown.clear();
        uint32_t ids[32] = {};
        DrmResources res{};
        res.connectors = uint64_t(reinterpret_cast<uintptr_t>(ids));  // NOLINT
        res.connector_count = 32;
        if( call(m_fd, drm_resources, &res) < 0 ) {
            return;
        }
        for(uint32_t i = 0; i < std::min(res.connector_count, 32U); ++i) {
            DrmMode mode{};
            DrmConnector c{};
            c.id = ids[i];
            c.modes = uint64_t(reinterpret_cast<uintptr_t>(&mode));  // NOLINT
            c.mode_count = 1;  // with none it would ask the monitor, which takes long
            DrmEncoder e{};
            if( call(m_fd, drm_connector, &c) < 0 || !c.encoder ) {
                continue;
            }
            e.id = c.encoder;
            if( call(m_fd, drm_encoder, &e) < 0 || !e.crtc ) {
                continue;
            }
            const auto same = std::find_if(m_shown.begin(), m_shown.end(), [&](const Shown& s) { return s.crtc.id == e.crtc; });
            if( same != m_shown.end() ) {
                same->connectors.push_back(ids[i]);
                continue;
            }
            Shown s{};
            s.crtc.id = e.crtc;
            if( call(m_fd, drm_get_crtc, &s.crtc) >= 0 && s.crtc.mode_valid && s.crtc.fb ) {
                s.connectors.push_back(ids[i]);
                m_shown.push_back(std::move(s));
            }
        }
    }

  public:
    /** Lets others draw. */
    bool leave(SDL_Window* w) {
        m_fd = -1;
#if defined(SDL_VIDEO_DRIVER_KMSDRM)
        SDL_SysWMinfo info;
        SDL_VERSION(&info.version);
        if( w && SDL_GetWindowWMInfo(w, &info) && SDL_SYSWM_KMSDRM == info.subsystem ) {
            m_fd = info.info.kmsdrm.drm_fd;
        }
#endif
        if( m_fd < 0 ) {
            return !w;  // without a window SDL has nothing open
        }
        note();
        if( call(m_fd, drm_drop_master, nullptr) < 0 ) {
            fprintf(stderr, "gamp: cannot leave the display to another console: %s\n", strerror(errno));
            return false;
        }
        return true;
    }
    /** Shows again what was seen. False if somebody else still has the display. */
    bool enter() {
        if( m_fd < 0 ) {
            return true;
        }
        if( call(m_fd, drm_set_master, nullptr) < 0 ) {
            return false;
        }
        for(Shown& s : m_shown) {
            s.crtc.connectors = uint64_t(reinterpret_cast<uintptr_t>(s.connectors.data()));  // NOLINT
            s.crtc.connector_count = uint32_t(s.connectors.size());
            if( call(m_fd, drm_set_crtc, &s.crtc) < 0 ) {
                fprintf(stderr, "gamp: cannot show the picture again: %s\n", strerror(errno));
            }
        }
        return true;
    }
};

/** The number of the console that is seen, or 0. */
unsigned seen_console() noexcept {
    const int fd = ::open("/sys/class/tty/tty0/active", O_RDONLY | O_CLOEXEC);
    if( fd < 0 ) {
        return 0;
    }
    char s[16] = "";
    const ssize_t n = read(fd, s, sizeof(s) - 1);
    ::close(fd);
    return n > 3 && strncmp(s, "tty", 3) == 0 ? unsigned(strtoul(s + 3, nullptr, 10)) : 0;
}

//
// The devices
//

enum class Kind { other, touchscreen, touchpad, absolute };

struct Axis {
    int least = 0, most = 0;
    float part(int v) const noexcept { return most > least ? std::clamp(float(v - least) / float(most - least), 0.0f, 1.0f) : 0.0f; }
};
struct Finger { int id = -1; int x = 0, y = 0; bool changed = false, down = false; };

struct Device {
    std::string path;
    dev_t dev = 0;
    int fd = -1;
    Kind kind = Kind::other;
    bool slots = false;     // tells of several fingers
    bool lost = false;      // events, after which it has to be asked for its state
    Axis x, y;
    int wheel_x = 0, wheel_y = 0, wheel_hx = 0, wheel_hy = 0;
    int dx = 0, dy = 0;
    int slot = 0;
    std::vector<Finger> fingers;
    // touchpad
    bool touching = false, tracked = false;
    int px = 0, py = 0, touches = 1;
    float moved = 0, scroll = 0;
    Uint32 since = 0;
};

/** Tells of the devices, by the environment variable GAMP_CONSOLE_DEBUG. */
bool debug() noexcept { static const bool v = nullptr != getenv("GAMP_CONSOLE_DEBUG"); return v; }

Logind logind;
Keymap keymap;
std::vector<Device> devices;
std::vector<std::string> ignored;  // paths that have nothing for us
bool active = false;
bool pressed[KEY_CNT] = {};
bool caps = false;
float rest_x = 0, rest_y = 0;
Uint32 last_scan = 0;
Uint8 last_button = 0;
Uint32 last_press = 0;
int last_x = 0, last_y = 0;
Uint8 clicks = 1;
SDL_FingerID mouse_finger = -1;
Display display;
std::mutex display_lock;     // held during a swap, and while the display changes hands
bool away = false;           // another console is seen, or will be soon. Written with the lock.
bool gone = false;           // it has been seen since
unsigned own_console = 0;
Uint32 away_since = 0, last_look = 0;

SDL_Window* target() noexcept {
    SDL_Window* w = SDL_GetKeyboardFocus();
    if( !w ) {
        w = SDL_GetMouseFocus();
    }
    // On a console the windows are few, and their IDs count from one.
    for(Uint32 id = 1; !w && id < 16; ++id) {
        w = SDL_GetWindowFromID(id);
    }
    return w;
}

void move_to(SDL_Window* w, float x, float y) noexcept {
    int width = 0, height = 0;
    SDL_GetWindowSize(w, &width, &height);
    // Moves the pointer that is seen, and posts the motion.
    SDL_WarpMouseInWindow(w, std::clamp(int(x), 0, std::max(0, width - 1)), std::clamp(int(y), 0, std::max(0, height - 1)));
}

void move_by(SDL_Window* w, float dx, float dy) noexcept {
    int x = 0, y = 0;
    SDL_GetMouseState(&x, &y);
    rest_x += dx;
    rest_y += dy;
    const int ix = int(rest_x), iy = int(rest_y);
    rest_x -= float(ix);
    rest_y -= float(iy);
    if( ix || iy ) {
        move_to(w, float(x + ix), float(y + iy));
    }
}

void button(SDL_Window* w, Uint8 which, bool down) noexcept {
    SDL_Event e{};
    int x = 0, y = 0;
    SDL_GetMouseState(&x, &y);
    if( down ) {
        const Uint32 now = SDL_GetTicks();
        const bool again = which == last_button && now - last_press < 500 && std::abs(x - last_x) < 8 && std::abs(y - last_y) < 8;
        clicks = again ? Uint8(clicks + 1) : Uint8(1);
        last_button = which, last_press = now, last_x = x, last_y = y;
    }
    e.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    e.button.windowID = SDL_GetWindowID(w);
    e.button.button = which;
    e.button.state = down ? SDL_PRESSED : SDL_RELEASED;
    e.button.clicks = clicks;
    e.button.x = x;
    e.button.y = y;
    SDL_PushEvent(&e);
}

void wheel(SDL_Window* w, float x, float y) noexcept {
    SDL_Event e{};
    e.type = SDL_MOUSEWHEEL;
    e.wheel.windowID = SDL_GetWindowID(w);
    e.wheel.x = int(x);
    e.wheel.y = int(y);
    e.wheel.preciseX = x;
    e.wheel.preciseY = y;
    SDL_GetMouseState(&e.wheel.mouseX, &e.wheel.mouseY);
    SDL_PushEvent(&e);
}

void text(SDL_Window* w, uint32_t c) noexcept {
    SDL_Event e{};
    e.type = SDL_TEXTINPUT;
    e.text.windowID = SDL_GetWindowID(w);
    char* s = e.text.text;
    if( c < 0x80 ) {
        *s++ = char(c);
    } else if( c < 0x800 ) {
        *s++ = char(0xc0 | c >> 6), *s++ = char(0x80 | (c & 63));
    } else {
        *s++ = char(0xe0 | (c >> 12 & 15)), *s++ = char(0x80 | (c >> 6 & 63)), *s++ = char(0x80 | (c & 63));
    }
    *s = 0;
    SDL_PushEvent(&e);
}

/** Returns false if the display has to stay ours. */
bool leave(SDL_Window* w) noexcept {
    const std::lock_guard<std::mutex> guard(display_lock);
    if( !display.leave(w) ) {
        return false;
    }
    away = true;
    gone = false;
    away_since = SDL_GetTicks();
    return true;
}

void enter(SDL_Window* w) noexcept {
    {
        const std::lock_guard<std::mutex> guard(display_lock);
        if( !display.enter() ) {
            return;  // soon
        }
        away = false;
    }
    last_scan = SDL_GetTicks() - 10000;  // the devices are ours again as well
    SDL_SetCursor(nullptr);              // draws it again
    if( w ) {
        // What was drawn meanwhile has not been seen.
        SDL_Event e{};
        e.type = SDL_WINDOWEVENT;
        e.window.windowID = SDL_GetWindowID(w);
        e.window.event = SDL_WINDOWEVENT_EXPOSED;
        SDL_PushEvent(&e);
    }
}

/** Follows the console that is seen. */
void look(SDL_Window* w) noexcept {
    const Uint32 now = SDL_GetTicks();
    if( !own_console || now - last_look < 50 ) {
        return;
    }
    last_look = now;
    const unsigned seen = seen_console();
    if( !seen ) {
        return;
    }
    if( seen != own_console ) {
        if( !away ) {
            leave(w);  // somebody else switched
        }
        gone = true;
    } else if( away && ( gone || now - away_since > 2000 ) ) {
        enter(w);
    }
}

void switch_to(SDL_Window* w, unsigned vt) noexcept {
    if( away || !own_console || vt == own_console || !leave(w) ) {
        return;
    }
    if( !logind.switchTo(vt) ) {
        enter(w);
    }
}

void key(SDL_Window* w, int code, int value) noexcept {
    if( code < 0 || code >= KEY_CNT || ( value == 0 && !pressed[code] ) ) {
        return;
    }
    pressed[code] = value != 0;
    if( code == KEY_CAPSLOCK && value == 1 ) {
        caps = !caps;
    }
    const bool shift = pressed[KEY_LEFTSHIFT] || pressed[KEY_RIGHTSHIFT], ctrl = pressed[KEY_LEFTCTRL] || pressed[KEY_RIGHTCTRL];
    const bool alt = pressed[KEY_LEFTALT], altgr = pressed[KEY_RIGHTALT];
    // The console does not interrupt programs any more, so there has to be a way out.
    if( value == 1 && code == KEY_BACKSPACE && ctrl && ( alt || altgr ) ) {
        SDL_Event q{};
        q.type = SDL_QUIT;
        SDL_PushEvent(&q);
        return;
    }
    // Nor does it switch by itself.
    if( ctrl && ( alt || altgr ) && ( ( KEY_F1 <= code && code <= KEY_F10 ) || KEY_F11 == code || KEY_F12 == code ) ) {
        if( value == 1 ) {
            switch_to(w, unsigned(code <= KEY_F10 ? code - KEY_F1 + 1 : code - KEY_F11 + 11));
        }
        if( value ) {
            pressed[code] = false;  // the program does not get to know of it
            return;
        }
    }
    const SDL_Scancode sc = to_scancode(code);
    if( SDL_SCANCODE_UNKNOWN == sc ) {
        return;
    }
    SDL_Event e{};
    e.type = value ? SDL_KEYDOWN : SDL_KEYUP;
    e.key.windowID = SDL_GetWindowID(w);
    e.key.state = value ? SDL_PRESSED : SDL_RELEASED;
    e.key.repeat = value == 2;
    e.key.keysym.scancode = sc;
    e.key.keysym.sym = SDL_GetKeyFromScancode(sc);
    e.key.keysym.mod = Uint16(( pressed[KEY_LEFTSHIFT] ? KMOD_LSHIFT : 0 ) | ( pressed[KEY_RIGHTSHIFT] ? KMOD_RSHIFT : 0 ) |
                              ( pressed[KEY_LEFTCTRL] ? KMOD_LCTRL : 0 ) | ( pressed[KEY_RIGHTCTRL] ? KMOD_RCTRL : 0 ) |
                              ( alt ? KMOD_LALT : 0 ) | ( altgr ? KMOD_RALT : 0 ) | ( caps ? KMOD_CAPS : 0 ));
    SDL_PushEvent(&e);
    if( value && !ctrl && !alt ) {
        const uint32_t c = keymap.character(code, shift, altgr, caps);
        if( c && SDL_IsTextInputActive() ) {
            text(w, c);
        }
    }
}

void finger(SDL_Window* w, Uint32 type, SDL_FingerID id, float x, float y) noexcept {
    SDL_Event e{};
    e.type = type;
    e.tfinger.windowID = SDL_GetWindowID(w);
    e.tfinger.touchId = 1;
    e.tfinger.fingerId = id;
    e.tfinger.x = x;
    e.tfinger.y = y;
    e.tfinger.pressure = type == SDL_FINGERUP ? 0.0f : 1.0f;
    SDL_PushEvent(&e);
    // As SDL does by itself for its own touch devices: the first finger is a mouse, unless the application does not want that.
    if( !SDL_GetHintBoolean(SDL_HINT_TOUCH_MOUSE_EVENTS, SDL_TRUE) ) {
        return;
    }
    if( type == SDL_FINGERDOWN && mouse_finger < 0 ) {
        mouse_finger = id;
    } else if( id != mouse_finger ) {
        return;
    }
    int width = 0, height = 0;
    SDL_GetWindowSize(w, &width, &height);
    move_to(w, x * float(width), y * float(height));
    if( type == SDL_FINGERDOWN ) {
        button(w, SDL_BUTTON_LEFT, true);
    } else if( type == SDL_FINGERUP ) {
        button(w, SDL_BUTTON_LEFT, false);
        mouse_finger = -1;
    }
}

template <size_t N> bool has(const unsigned long (&bits)[N], int bit) noexcept {
    constexpr int n = 8 * sizeof(unsigned long);
    return size_t(bit / n) < N && ( bits[bit / n] >> (bit % n) & 1 );
}

Axis axis(int fd, int code) noexcept {
    struct input_absinfo a{};
    return ioctl(fd, EVIOCGABS(code), &a) >= 0 ? Axis{a.minimum, a.maximum} : Axis{};
}

/** What the device is. False if it has neither keys nor movements. */
bool classify(Device& d) noexcept {
    unsigned long ev[4] = {}, keys[KEY_CNT / 32 + 1] = {}, abs[ABS_CNT / 32 + 1] = {}, props[4] = {};
    ioctl(d.fd, EVIOCGBIT(0, sizeof(ev)), ev);
    ioctl(d.fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys);
    ioctl(d.fd, EVIOCGBIT(EV_ABS, sizeof(abs)), abs);
    ioctl(d.fd, EVIOCGPROP(sizeof(props)), props);
    if( !has(ev, EV_KEY) && !has(ev, EV_REL) ) {
        return false;
    }
    if( has(ev, EV_ABS) && ( has(abs, ABS_X) || has(abs, ABS_MT_POSITION_X) ) ) {
        if( has(keys, BTN_GAMEPAD) || has(keys, BTN_JOYSTICK) ) {
            return false;
        }
        d.slots = has(abs, ABS_MT_SLOT) && has(abs, ABS_MT_TRACKING_ID);
        d.x = axis(d.fd, d.slots ? ABS_MT_POSITION_X : ABS_X);
        d.y = axis(d.fd, d.slots ? ABS_MT_POSITION_Y : ABS_Y);
        if( has(keys, BTN_TOOL_FINGER) && !has(props, INPUT_PROP_DIRECT) ) {
            d.kind = Kind::touchpad;
        } else if( has(props, INPUT_PROP_DIRECT) || d.slots || has(keys, BTN_TOUCH) ) {
            d.kind = Kind::touchscreen;
        } else {
            d.kind = Kind::absolute;
        }
        const Axis s = d.slots ? axis(d.fd, ABS_MT_SLOT) : Axis{};
        d.fingers.resize(size_t(std::clamp(s.most + 1, 1, 32)));
    }
    return true;
}

void scan() noexcept {
    last_scan = SDL_GetTicks();
    DIR* dir = opendir("/dev/input");
    if( !dir ) {
        return;
    }
    std::vector<std::string> there;
    while( const struct dirent* e = readdir(dir) ) {
        if( strncmp(e->d_name, "event", 5) == 0 ) {
            there.push_back(std::string("/dev/input/") + e->d_name);
        }
    }
    closedir(dir);
    // A path may come back as another device.
    std::erase_if(ignored, [&](const std::string& p) { return std::find(there.begin(), there.end(), p) == there.end(); });
    for(const std::string& path : there) {
        if( std::find(ignored.begin(), ignored.end(), path) != ignored.end() ||
            std::any_of(devices.begin(), devices.end(), [&](const Device& d) { return d.path == path; }) ) {
            continue;
        }
        struct stat st{};
        if( stat(path.c_str(), &st) != 0 ) {
            continue;
        }
        if( access(path.c_str(), R_OK) == 0 ) {
            ignored.push_back(path);  // SDL has it
            continue;
        }
        Device d;
        d.path = path;
        d.dev = st.st_rdev;
        d.fd = logind.take(st.st_rdev);
        if( d.fd < 0 ) {
            continue;  // perhaps later, when this console is seen again
        }
        const bool useful = classify(d);
        if( debug() ) {
            static const char* const kinds[] = {"keys or mouse", "touchscreen", "touchpad", "absolute"};
            char name[128] = "";
            ioctl(d.fd, EVIOCGNAME(sizeof(name) - 1), name);
            fprintf(stderr, "gamp: %s '%s' %s\n", path.c_str(), name, useful ? kinds[int(d.kind)] : "not used");
        }
        if( !useful ) {
            ::close(d.fd);
            logind.release(d.dev);
            ignored.push_back(path);
            continue;
        }
        fcntl(d.fd, F_SETFL, fcntl(d.fd, F_GETFL) | O_NONBLOCK);
        devices.push_back(std::move(d));
    }
}

void touchscreen_sync(SDL_Window* w, Device& d) noexcept {
    for(size_t i = 0; i < d.fingers.size(); ++i) {
        Finger& f = d.fingers[i];
        if( !f.changed ) {
            continue;
        }
        f.changed = false;
        const float x = d.x.part(f.x), y = d.y.part(f.y);
        if( f.id >= 0 ) {
            finger(w, f.down ? SDL_FINGERMOTION : SDL_FINGERDOWN, SDL_FingerID(i), x, y);
            f.down = true;
        } else if( f.down ) {
            finger(w, SDL_FINGERUP, SDL_FingerID(i), x, y);
            f.down = false;
        }
    }
}

void touchpad_sync(SDL_Window* w, Device& d) noexcept {
    // The first finger moves the pointer, and with a second one it scrolls.
    int x = d.fingers[0].x, y = d.fingers[0].y;
    for(const Finger& f : d.fingers) {
        if( f.id >= 0 ) {
            x = f.x, y = f.y;
            break;
        }
    }
    int width = 0, height = 0;
    SDL_GetWindowSize(w, &width, &height);
    const Uint32 now = SDL_GetTicks();
    if( d.touching ) {
        if( !d.tracked ) {
            d.tracked = true;
            d.since = now;
            d.moved = 0;
        } else {
            // Across the pad is across two thirds of the window.
            const float scale = float(std::max(width, 1)) / 1.5f / float(std::max(1, d.x.most - d.x.least));
            const float dx = float(x - d.px) * scale, dy = float(y - d.py) * scale;
            // A jump is another finger's place.
            if( std::abs(dx) + std::abs(dy) < float(width) / 6 ) {
                d.moved += std::abs(dx) + std::abs(dy);
                if( d.touches >= 2 ) {
                    d.scroll += dy;
                    while( std::abs(d.scroll) >= 24 ) {
                        const float s = d.scroll > 0 ? 1.0f : -1.0f;
                        wheel(w, 0, s);
                        d.scroll -= 24 * s;
                    }
                } else if( d.moved > 3 ) {
                    move_by(w, dx, dy);
                }
            }
        }
        d.px = x, d.py = y;
    } else if( d.tracked ) {
        d.tracked = false;
        d.scroll = 0;
        if( now - d.since < 200 && d.moved < 8 ) {
            const Uint8 b = d.touches >= 2 ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
            button(w, b, true);
            button(w, b, false);
        }
        d.touches = 1;
    }
}

void sync(SDL_Window* w, Device& d) noexcept {
    if( d.dx || d.dy ) {
        move_by(w, float(d.dx), float(d.dy));
        d.dx = d.dy = 0;
    }
    if( d.wheel_hx || d.wheel_hy ) {
        wheel(w, float(d.wheel_hx) / 120, float(d.wheel_hy) / 120);
    } else if( d.wheel_x || d.wheel_y ) {
        wheel(w, float(d.wheel_x), float(d.wheel_y));
    }
    d.wheel_x = d.wheel_y = d.wheel_hx = d.wheel_hy = 0;
    if( Kind::touchscreen == d.kind ) {
        touchscreen_sync(w, d);
    } else if( Kind::touchpad == d.kind ) {
        touchpad_sync(w, d);
    } else if( Kind::absolute == d.kind && d.fingers[0].changed ) {
        int width = 0, height = 0;
        SDL_GetWindowSize(w, &width, &height);
        d.fingers[0].changed = false;
        move_to(w, d.x.part(d.fingers[0].x) * float(width), d.y.part(d.fingers[0].y) * float(height));
    }
}

void handle(SDL_Window* w, Device& d, const struct input_event& e) noexcept {
    switch( e.type ) {
        case EV_SYN:
            if( SYN_DROPPED == e.code ) {
                d.lost = true;
            } else if( SYN_REPORT == e.code ) {
                if( d.lost ) {
                    // Nothing shall seem to be held for ever.
                    d.lost = false;
                    for(Finger& f : d.fingers) {
                        f.id = -1, f.changed = f.down;
                    }
                    d.touching = false;
                    for(int k = 0; k < KEY_CNT; ++k) {
                        if( pressed[k] ) {
                            key(w, k, 0);
                        }
                    }
                }
                sync(w, d);
            }
            break;
        case EV_REL:
            switch( e.code ) {
                case REL_X: d.dx += e.value; break;
                case REL_Y: d.dy += e.value; break;
                case REL_WHEEL: d.wheel_y += e.value; break;
                case REL_HWHEEL: d.wheel_x += e.value; break;
                case REL_WHEEL_HI_RES: d.wheel_hy += e.value; break;
                case REL_HWHEEL_HI_RES: d.wheel_hx += e.value; break;
                default: break;
            }
            break;
        case EV_ABS: {
            if( d.fingers.empty() ) {
                break;
            }
            if( ABS_MT_SLOT == e.code ) {
                d.slot = std::clamp(e.value, 0, int(d.fingers.size()) - 1);
                break;
            }
            Finger& f = d.fingers[size_t(d.slot)];
            if( e.code == ( d.slots ? ABS_MT_POSITION_X : ABS_X ) ) {
                f.x = e.value, f.changed = true;
            } else if( e.code == ( d.slots ? ABS_MT_POSITION_Y : ABS_Y ) ) {
                f.y = e.value, f.changed = true;
            } else if( d.slots && ABS_MT_TRACKING_ID == e.code ) {
                f.id = e.value, f.changed = true;
            }
            break;
        }
        case EV_KEY:
            if( BTN_TOUCH == e.code ) {
                d.touching = e.value != 0;
                if( !d.slots && !d.fingers.empty() ) {
                    d.fingers[0].id = e.value ? 0 : -1, d.fingers[0].changed = true;
                }
            } else if( BTN_TOOL_DOUBLETAP == e.code ) {
                if( e.value ) {
                    d.touches = 2;
                }
            } else if( BTN_LEFT <= e.code && e.code <= BTN_EXTRA ) {
                static const Uint8 to[] = {SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT, SDL_BUTTON_MIDDLE, SDL_BUTTON_X1, SDL_BUTTON_X2};
                sync(w, d);  // it is pressed where it was moved to
                button(w, to[e.code - BTN_LEFT], e.value != 0);
            } else if( e.code < BTN_MISC || e.code > BTN_GEAR_UP ) {
                key(w, e.code, e.value);
            }
            break;
        default: break;
    }
}

}  // namespace

void gamp::console::prepare() noexcept {
    if( !getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY") ) {
        keymap.load();
    }
}

void gamp::console::open() noexcept {
    const char* driver = SDL_GetCurrentVideoDriver();
    if( active || !driver || strcmp(driver, "KMSDRM") != 0 ) {
        return;
    }
    // If SDL may have all, there is nothing to do.
    bool needed = false;
    if( DIR* dir = opendir("/dev/input") ) {
        while( const struct dirent* e = readdir(dir) ) {
            if( strncmp(e->d_name, "event", 5) == 0 && access((std::string("/dev/input/") + e->d_name).c_str(), R_OK) != 0 ) {
                needed = true;
            }
        }
        closedir(dir);
    }
    if( !needed ) {
        return;
    }
    if( !logind.open() ) {
        fprintf(stderr, "gamp: no keyboard and mouse: this needs a login on this console, root or the group input\n");
        logind.close();
        return;
    }
    const char* vt = getenv("XDG_VTNR");
    own_console = vt ? unsigned(strtoul(vt, nullptr, 10)) : 0;
    if( !own_console ) {
        own_console = seen_console();
    }
    active = true;
    scan();
}

void gamp::console::poll() noexcept {
    if( !active ) {
        return;
    }
    SDL_Window* const w = target();
    look(w);
    if( SDL_GetTicks() - last_scan > 2000 ) {
        logind.drain();
        if( !away ) {
            scan();
        } else {
            last_scan = SDL_GetTicks();
        }
    }
    for(size_t i = 0; i < devices.size(); ) {
        struct input_event e[64];
        ssize_t n;
        while( ( n = read(devices[i].fd, e, sizeof(e)) ) > 0 ) {
            if( debug() ) {
                fprintf(stderr, "gamp: %s %d events, first %d/%d/%d, window %p\n", devices[i].path.c_str(), int(size_t(n) / sizeof(e[0])),
                        e[0].type, e[0].code, e[0].value, (void*)w);
            }
            for(size_t k = 0; w && k < size_t(n) / sizeof(e[0]); ++k) {
                handle(w, devices[i], e[k]);
            }
        }
        if( 0 == n || ( n < 0 && errno != EAGAIN && errno != EINTR ) ) {
            // Unplugged, or another console is seen now. What was held is not any more.
            for(int k = 0; w && k < KEY_CNT; ++k) {
                if( pressed[k] ) {
                    key(w, k, 0);
                }
            }
            ::close(devices[i].fd);
            logind.release(devices[i].dev);
            devices.erase(devices.begin() + std::ptrdiff_t(i));
        } else {
            ++i;
        }
    }
}

void gamp::console::close() noexcept {
    for(const Device& d : devices) {
        ::close(d.fd);
        logind.release(d.dev);
    }
    devices.clear();
    ignored.clear();
    logind.close();
    active = false;
}

bool gamp::console::may_swap() noexcept {
    display_lock.lock();
    if( !away ) {
        return true;
    }
    display_lock.unlock();
    // Nobody sees it, so the program need not hurry.
    SDL_Delay(50);
    return false;
}

void gamp::console::swapped() noexcept { display_lock.unlock(); }

#else

void gamp::console::prepare() noexcept { }
void gamp::console::open() noexcept { }
void gamp::console::poll() noexcept { }
void gamp::console::close() noexcept { }
bool gamp::console::may_swap() noexcept { return true; }
void gamp::console::swapped() noexcept { }

#endif
