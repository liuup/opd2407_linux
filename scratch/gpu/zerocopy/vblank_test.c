// Check DRM vblank waits / events on mediatek-drm (needed by Xorg Present for vsynced swaps).
// usage: vblank_test [/dev/dri/card1] [pipe]
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

static double now(void)
{
   struct timespec ts;
   clock_gettime(CLOCK_MONOTONIC, &ts);
   return ts.tv_sec + ts.tv_nsec / 1e9;
}

static int events, seq_events;
static void seq_handler(int fd, uint64_t seq, uint64_t ns, uint64_t user_data)
{
   (void)fd; (void)ns; (void)user_data;
   seq_events++;
   if (seq_events <= 3)
      printf("  sequence event %llu\n", (unsigned long long)seq);
}
static void vbl_handler(int fd, unsigned seq, unsigned sec, unsigned usec, void *data)
{
   (void)fd; (void)sec; (void)usec; (void)data;
   events++;
   if (events <= 3)
      printf("  event seq %u\n", seq);
}

int main(int argc, char **argv)
{
   const char *dev = argc > 1 ? argv[1] : "/dev/dri/card1";
   int pipe = argc > 2 ? atoi(argv[2]) : 0;
   int fd = open(dev, O_RDWR | O_CLOEXEC);
   if (fd < 0) { perror(dev); return 1; }
   unsigned high = pipe > 1 ? ((unsigned)pipe << DRM_VBLANK_HIGH_CRTC_SHIFT) & DRM_VBLANK_HIGH_CRTC_MASK
                            : (pipe == 1 ? DRM_VBLANK_SECONDARY : 0);

   // 1) blocking relative waits
   double t0 = now();
   int ok = 0;
   for (int i = 0; i < 60; i++) {
      drmVBlank vbl = { .request = { .type = DRM_VBLANK_RELATIVE | high, .sequence = 1 } };
      if (drmWaitVBlank(fd, &vbl)) { printf("drmWaitVBlank failed: %s\n", strerror(errno)); break; }
      ok++;
      if (i == 0) printf("blocking: first seq %u\n", vbl.reply.sequence);
   }
   double dt = now() - t0;
   if (ok) printf("blocking: %d waits in %.3f s -> %.1f Hz\n", ok, dt, ok / dt);

   // 2) event based (what Xorg Present uses)
   drmEventContext ev = { .version = 2, .vblank_handler = vbl_handler };
   t0 = now();
   for (int i = 0; i < 60; i++) {
      drmVBlank vbl = { .request = { .type = DRM_VBLANK_RELATIVE | DRM_VBLANK_EVENT | high, .sequence = 1 } };
      if (drmWaitVBlank(fd, &vbl)) { printf("event request failed: %s\n", strerror(errno)); break; }
      struct pollfd p = { .fd = fd, .events = POLLIN };
      if (poll(&p, 1, 500) <= 0) { printf("no vblank event within 500 ms (request %d)\n", i); break; }
      drmHandleEvent(fd, &ev);
   }
   dt = now() - t0;
   printf("events: %d in %.3f s -> %.1f Hz\n", events, dt, events / dt);

   // 3) CRTC sequence API (what Xorg modesetting uses for Present)
   drmModeRes *res = drmModeGetResources(fd);
   uint32_t crtc_id = res && res->count_crtcs > pipe ? res->crtcs[pipe] : 0;
   uint64_t seq = 0, ns = 0;
   int r = drmCrtcGetSequence(fd, crtc_id, &seq, &ns);
   printf("drmCrtcGetSequence(crtc %u): %d %s seq %llu\n", crtc_id, r, r ? strerror(errno) : "",
          (unsigned long long)seq);
   drmEventContext ev3 = { .version = 4, .sequence_handler = seq_handler };
   t0 = now();
   for (int i = 0; i < 60; i++) {
      uint64_t queued = 0;
      if (drmCrtcQueueSequence(fd, crtc_id, DRM_CRTC_SEQUENCE_RELATIVE, 1, &queued, i)) {
         printf("drmCrtcQueueSequence failed: %s\n", strerror(errno));
         break;
      }
      struct pollfd p = { .fd = fd, .events = POLLIN };
      if (poll(&p, 1, 500) <= 0) { printf("no sequence event within 500 ms (request %d)\n", i); break; }
      drmHandleEvent(fd, &ev3);
   }
   dt = now() - t0;
   printf("sequence events: %d in %.3f s -> %.1f Hz\n", seq_events, dt, seq_events / dt);
   drmModeFreeResources(res);
   close(fd);
   return 0;
}
