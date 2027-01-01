/*
 * SPDX-License-Identifier: MIT
 *
 * SDL's pictures for a console have an alpha channel, and many displays take only such without one. Nothing shows through
 * the last layer anyway: so the kernel is told that they have none.
 */
#include <stdarg.h>
#include <stdint.h>
#include <sys/syscall.h>
#include <unistd.h>

struct fb2 { uint32_t id, width, height, format; };

__attribute__((visibility("default"))) int opaque(int fd, unsigned long what, ...) __asm__("ioctl");
int opaque(int fd, unsigned long what, ...) {
  va_list a;
  va_start(a, what);
  void* p = va_arg(a, void*);
  va_end(a);
  if ((what & 0xffff) == 0x64b8 && ((struct fb2*)p)->format == 0x34325241) ((struct fb2*)p)->format = 0x34325258;  // DRM_IOCTL_MODE_ADDFB2, AR24 to XR24
  return syscall(SYS_ioctl, fd, what, p);
}
