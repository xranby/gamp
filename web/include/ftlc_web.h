/*
 * SPDX-License-Identifier: MIT
 *
 * Included before each source, see examples/CMakeLists.txt. A page has no users and no second handle of a file, and ftlc
 * says so when it compiles. Emscripten has functions for these that fail when they are called, and so has this.
 */
#ifndef FTLC_WEB_H_
#define FTLC_WEB_H_

#include <errno.h>
#include <sys/types.h>
#include <unistd.h>

static inline int ftlc_web_dup(int) { errno = ENOSYS; return -1; }
static inline int ftlc_web_seteuid(uid_t) { errno = ENOSYS; return -1; }
static inline int ftlc_web_setegid(gid_t) { errno = ENOSYS; return -1; }
static inline int ftlc_web_setgroups(size_t, const gid_t*) { errno = ENOSYS; return -1; }
static inline int ftlc_web_getgroups(int, gid_t*) { return 0; }

// Names, not calls: so ::dup(..) is found, and a class may still have a dup() of its own.
#define dup ftlc_web_dup
#define seteuid ftlc_web_seteuid
#define setegid ftlc_web_setegid
#define setgroups ftlc_web_setgroups
#define getgroups ftlc_web_getgroups

#endif /* FTLC_WEB_H_ */
