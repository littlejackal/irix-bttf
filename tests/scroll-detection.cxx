// Random scrolls and edits, checked through a slow client: after every update the
// client's picture must equal the server's. Also checks that a plain scroll is sent as a copy.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include <rfb/ComparingUpdateTracker.h>
#include <rfb/PixelBuffer.h>
using namespace rfb;
static const int W = 700, H = 500;
typedef std::vector<uint32_t> Pic;

static void put(ManagedPixelBuffer& pb, const Rect& r, const Pic& p) {
  pb.imageRect(r, p.data() + r.tl.y * W + r.tl.x, W);
}
static Pic get(ManagedPixelBuffer& pb) { Pic p(W * H); pb.getImage(p.data(), pb.getRect()); return p; }

int main() {
  PixelFormat pf(32, 24, false, true, 255, 255, 255, 16, 8, 0);
  int bad = 0; long sent = 0, copiedPixels = 0, scrolls = 0, full = 0;
  for (int seed = 0; seed < 60; seed++) {
    srand(seed);
    ManagedPixelBuffer fb(pf, W, H), client(pf, W, H);
    ComparingUpdateTracker tracker(&fb);
    SimpleUpdateTracker pending;
    Pic p(W * H, 0xffffff);
    int kind = seed % 3; // 0: text-like, 1: noise, 2: repeating rows
    auto content = [&](int x, int y) -> uint32_t {
      if (kind == 1) return rand() & 0xffffff;
      if (kind == 2) return ((y % 20) < 8 && (x * 7 + y % 20) % 5 == 0) ? 0 : 0xffffff;
      return (y % 18 < 12 && x % 90 < 80 && rand() % 3 == 0) ? (rand() % 4) * 0x404040 : 0xffffff;
    };
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) p[y * W + x] = content(x, y);
    put(fb, fb.getRect(), p);
    for (int step = 0; step < 60; step++) {
      int what = rand() % 10;
      if (what < 7) { // scroll an area, perhaps with a fixed header
        int l = rand() % 200, r = W - rand() % 200, t = rand() % 100, b = H - rand() % 60;
        if (rand() % 2) { l = 0; r = W; t = 60; b = H; }
        int d = (rand() % 2 ? 1 : -1) * (1 + rand() % 150);
        Pic q = p;
        for (int y = t; y < b; y++) for (int x = l; x < r; x++) {
          int s = y - d;
          q[y * W + x] = (s >= t && s < b) ? p[s * W + x] : content(x, y);
        }
        p = q; Rect a(l, t, r, b); put(fb, a, p); tracker.add_changed(Region(a)); scrolls++; full += a.area();
      }
      if (what > 5) { // change something small, also right after a scroll
        int x0 = rand() % (W - 80), y0 = rand() % (H - 60), w = 1 + rand() % 80, h = 1 + rand() % 60;
        uint32_t c = rand() & 0xffffff;
        for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) p[y * W + x] = c;
        Rect a(x0, y0, x0 + w, y0 + h); put(fb, a, p); tracker.add_changed(Region(a)); full += a.area();
      }
      UpdateInfo ui;
      tracker.compare(); tracker.getUpdateInfo(&ui, fb.getRect()); tracker.clear();
      pending.add_copied(ui.copied, ui.copy_delta); pending.add_changed(ui.changed);
      if (rand() % 3 == 0) continue; // the client isn't ready yet
      pending.getUpdateInfo(&ui, fb.getRect()); pending.clear();
      std::vector<Rect> rs;
      ui.copied.get_rects(&rs, ui.copy_delta.x <= 0, ui.copy_delta.y <= 0);
      for (const Rect& r : rs) { client.copyRect(r, ui.copy_delta); copiedPixels += r.area(); }
      ui.changed.get_rects(&rs);
      for (const Rect& r : rs) { put(client, r, p); sent += r.area(); }
      if (get(client) != p) { bad++; printf("seed %d step %d: picture differs\n", seed, step); break; }
    }
  }
  printf("%ld scrolls, %ld Mpixels changed, %ld sent, %ld copied, %d bad\n", scrolls, full / 1000000, sent / 1000000, copiedPixels / 1000000, bad);
  return bad != 0 || copiedPixels < sent;
}
