/*
 * SPDX-License-Identifier: MIT
 *
 * What the kernel starts first on a system that is nothing but one program of gamp: it loads the drivers of modules.txt, writes what
 * udev would know of keyboards and mice, starts /bin/app, and turns the computer off when that ends. See scripts/build-system-image.sh.
 */
#include <fcntl.h>
#include <linux/input.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/sysmacros.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return t.tv_sec + t.tv_nsec / 1e9; }
// There is no udev. libudev, by which SDL finds its input devices, reads what udev would have written of them.
static void inputs(void) {
  mkdir("/run", 0755), mkdir("/run/udev", 0755), mkdir("/run/udev/data", 0755);
  for (int i = 0; i < 64; i++) {
    char p[64]; unsigned char key[KEY_MAX / 8 + 1] = {0}, prop[4] = {0}; struct stat st;
    snprintf(p, sizeof p, "/dev/input/event%d", i);
    int fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) continue;
    fstat(fd, &st), ioctl(fd, EVIOCGBIT(EV_KEY, sizeof key), key), ioctl(fd, EVIOCGPROP(sizeof prop), prop), close(fd);
#define HAS(a, b) (a[(b) / 8] >> (b) % 8 & 1)
    snprintf(p, sizeof p, "/run/udev/data/c%d:%d", major(st.st_rdev), minor(st.st_rdev));
    FILE* f = fopen(p, "w");
    fputs("I:1\nE:ID_INPUT=1\n", f);
    if (HAS(key, KEY_ENTER)) fputs("E:ID_INPUT_KEY=1\n", f);
    if (HAS(key, KEY_SPACE) && HAS(key, KEY_A)) fputs("E:ID_INPUT_KEYBOARD=1\n", f);
    if (HAS(prop, INPUT_PROP_DIRECT) && HAS(key, BTN_TOUCH)) fputs("E:ID_INPUT_TOUCHSCREEN=1\n", f);
    else if (HAS(key, BTN_TOOL_FINGER)) fputs("E:ID_INPUT_TOUCHPAD=1\n", f);
    else if (HAS(key, BTN_LEFT)) fputs("E:ID_INPUT_MOUSE=1\n", f);
    fclose(f);
  }
}
static long rss(int pid) { char p[64], l[256]; long v = 0; snprintf(p, sizeof p, "/proc/%d/status", pid); FILE* f = fopen(p, "r"); while (f && fgets(l, sizeof l, f)) if (!strncmp(l, "VmRSS:", 6)) v = atol(l + 6); if (f) fclose(f); return v / 1024; }
static int given(const char* what) { char l[1024] = ""; int fd = open("/proc/cmdline", O_RDONLY); if (fd >= 0) { read(fd, l, sizeof l - 1); close(fd); } return strstr(l, what) != 0; }
// With "measure" on the kernel's command line: when the display shows the first picture of the application
static void measure(double a, double b, int pid) {
  static char l[65536];
  mount("debug", "/sys/kernel/debug", "debugfs", 0, 0);
  for (;;) {
    for (int k = 0; k < 3; k++) {
      snprintf(l, 64, "/sys/kernel/debug/dri/%d/state", k);
      int fd = open(l, O_RDONLY); if (fd < 0) continue;
      int n = read(fd, l, sizeof l - 1); close(fd); l[n > 0 ? n : 0] = 0;
      if (strstr(l, "allocated by") && !strstr(l, "allocated by = [fbcon]") && !strstr(l, "allocated by = swapper")) {
        double c = now(); usleep(4000000);
        char name[128] = ""; sscanf(strstr(l, "allocated by"), "%127[^\n]", name);
        printf("BOOT init %.3f graphics %.3f picture %.3f memory %ld (%s)\n", a, b, c, rss(pid), name); fflush(stdout);
        kill(pid, 9); usleep(200000); sync(); syscall(SYS_reboot, 0xfee1dead, 672274793, 0x4321fedc, 0);
      }
    }
    usleep(2000);
  }
}
int main(void) {
  double a = now();
  mkdir("/proc", 0755), mkdir("/sys", 0755), mkdir("/dev", 0755), mkdir("/tmp", 01777);
  mount("proc", "/proc", "proc", 0, 0), mount("sys", "/sys", "sysfs", 0, 0), mount("dev", "/dev", "devtmpfs", 0, 0), mount("tmp", "/tmp", "tmpfs", 0, 0);
  mkdir("/dev/shm", 01777);
  FILE* f = fopen("/modules.txt", "r");
  if (f) { for (char m[256]; fgets(m, sizeof m, f);) { m[strcspn(m, "\n")] = 0; int fd = open(m, O_RDONLY | O_CLOEXEC); if (fd < 0 || syscall(SYS_finit_module, fd, "", 0)) printf("init: %s is not loaded\n", m); close(fd); } fclose(f); }
  for (int i = 0; i < 1000 && access("/dev/dri/card0", F_OK) && access("/dev/dri/card1", F_OK); i++) usleep(5000);
  double b = now();
  setenv("HOME", "/tmp", 1), setenv("SDL_VIDEODRIVER", "kmsdrm", 0), setenv("SDL_AUDIODRIVER", "dummy", 0), setenv("SDL_VIDEO_GL_DRIVER", "libGLESv2.so.2", 1), setenv("XDG_RUNTIME_DIR", "/tmp", 1), setenv("PATH", "/bin", 1), setenv("LD_LIBRARY_PATH", "/app/lib", 1); if (!access("/lib/opaque.so", F_OK)) setenv("LD_PRELOAD", "/lib/opaque.so", 1);
  inputs();
  int p[2]; if (pipe(p)) return 1;
  int pid = fork();
  if (!pid) { dup2(p[1], 1), dup2(p[1], 2), close(p[0]), close(p[1]); execl("/bin/app", "/bin/app", (char*)0); perror("app"); _exit(127); }
  close(p[1]);
  if (given("measure") && !fork()) measure(a, b, pid);
  FILE* in = fdopen(p[0], "r");
  for (char l[1024]; fgets(l, sizeof l, in);) fputs(l, stdout);
  int st = 0; waitpid(pid, &st, WNOHANG); printf("init: app ended, status %x\n", st);
  if (given("stay")) { puts("init: it stays on, so that this can be read"); fflush(stdout); for (;;) pause(); }
  fflush(stdout); sync(); syscall(SYS_reboot, 0xfee1dead, 672274793, 0x4321fedc, 0);
  for (;;) pause();
}
