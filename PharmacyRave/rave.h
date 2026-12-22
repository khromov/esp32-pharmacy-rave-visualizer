// rave.h — PharmacyRave's core, the same on the board and in the desktop simulator (tools/rave_sim.cpp): the LED panel,
// what the music is doing (A), keyframes, a font, the shared heavy backgrounds (bg_*), the motif's distortion (warp_*),
// and the show (which scene, the dissolve between two, the cycling hue). No Halo, no Arduino in here: a scene file
// includes only this. How to write a scene: SCENES.md.
#pragma once
#ifdef ARDUINO
#pragma GCC optimize("O3", "fast-math")
#include <esp_attr.h>
#include <esp_heap_caps.h>
#define RAVE_IRAM IRAM_ATTR __attribute__((noinline))
#else
#define RAVE_IRAM
#endif
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- The panel: LG × LG LEDs, those whose middle lies within LRAD of the middle are on the round glass ----------
#define LG 66
#define LN (LG * LG)
#define LMID 33.0f  // the middle in LED units: LED (i, j) has its middle at u = i + 0.5 − LMID, w = j + 0.5 − LMID
#define LRAD 32.6f
#define NB 32       // spectrum bands, 60 Hz … 10 kHz on a log scale
#define RPI 3.14159265f

static int8_t row_i0[LG], row_i1[LG];  // each LED row: its first and last LED on the glass (i0 > i1: none)
static float L_r[LN];                  // an LED's distance from the middle, LED units
static uint8_t L_a[LN];                // its angle: 0 — straight up, 64 — right, 128 — down (clockwise)
static uint8_t L_n[LN], L_n2[LN];      // two fixed random numbers per LED
#define R_CAP 460                      // 8-fold unique radii on the 66x66 circle (~430)
static uint16_t Q_rid[33 * 33];        // quadrant (min(i,65-i), min(j,65-j)) -> unique radius index 0..r_n-1
static float R_q[R_CAP];               // r / LRAD for each unique radius
static uint16_t R_cs_q[R_CAP];         // L_cs / 2.6 in Q4.12 (the tunnel background)
static uint8_t R_cs_h[R_CAP];          // (int)(L_cs * 2) | (frac ? 0x80 : 0)
static int r_n;
struct WMat {
  float fc, fs;
};
static WMat W_mat[R_CAP];              // per-frame combined bulge * (cos, sin)(twist) per unique radius
struct BgPlus {
  uint16_t k;
  uint8_t d2;
};
static BgPlus L_plus_list[700];        // the lit plus-sign LEDs on the glass, sorted by row
static uint16_t L_plus_row[LG + 1];    // start index in L_plus_list for each row j
static uint8_t L_spec_b[256];          // L_a -> spectrum band 0..NB-1
static float SIN_T[1280];  // 1024 + 256 so cos is SIN_T[idx + 256] without wrapping
static uint8_t hpal[256][3];           // hue → full-saturation RGB

// ---------- Small fast helpers (no libm in per-LED loops: sinf, expf, atan2f cost hundreds of cycles on the S3) ----------
static inline float rclamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static inline float rmin(float a, float b) { return a < b ? a : b; }
static inline float rmax(float a, float b) { return a > b ? a : b; }
static inline int rfloor(float x) {
  const int i = (int)x;
  return i - (x < i);
}
static inline float rfrac(float x) { return x - rfloor(x); }
static inline float rsqrt(float x) {  // √x, ~20 cycles
  if (x <= 0) return 0;
  union {
    float f;
    uint32_t i;
  } u = {x};
  u.i = 0x5f3759df - (u.i >> 1);
  float y = u.f;
  y = y * (1.5f - 0.5f * x * y * y);
  y = y * (1.5f - 0.5f * x * y * y);
  return x * y;
}
static inline float rsin(float x) { return SIN_T[rfloor(x * (1024 / (2 * RPI))) & 1023]; }  // (nearest of 1024)
static inline float rcos(float x) { return SIN_T[(rfloor(x * (1024 / (2 * RPI))) & 1023) + 256]; }
static uint32_t rng_s = 0x12345678;
static inline uint32_t rrand() { return rng_s ^= rng_s << 13, rng_s ^= rng_s >> 17, rng_s ^= rng_s << 5; }
static inline float rrandf() { return (rrand() >> 8) * (1.0f / 16777216); }  // 0..1
static inline uint8_t clamp8(float v) { return v <= 0 ? 0 : v >= 255 ? 255 : (uint8_t)v; }
// Memory for big per-LED state: PSRAM on the board (keep internal RAM for the hot tables), plain calloc in the simulator
static inline void *rave_alloc(size_t n) {
#ifdef ARDUINO
  void *p = heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM);
  return p ? p : calloc(1, n);
#else
  return calloc(1, n);
#endif
}

// ---------- What the music is doing (rave_audio.h fills it once a frame) ----------
struct RaveAudio {
  float lvl[NB];           // each band 0..1 (automatic gain: the loudest band sits near 1), up fast, down 1.6 a second
  float E, BASS, MID, TREB;  // smoothed 0..1: all bands, 60–140 Hz, ~200 Hz–2 kHz, ~3–10 kHz
  float K;                 // the kick: jumps to the beat's strength on each beat, decays (~0.16 s)
  bool beat;               // a beat in this frame
  float beat_str;          // its strength, 0.25..1
  bool drop;               // a drop in this frame (the loudness jumped well over its long average)
  float bpm;               // the tempo, 80–160; 0 — no steady beat
  float since_beat;        // seconds since the last beat (long — a breakdown or silence)
  float loud_s, loud_l;    // loudness, dBFS: short (0.3 s) and long (6 s) averages
  int beats;               // beats so far
};
static RaveAudio A;
// The show's (rave_show.h sets them each frame; scenes may read them): the hue added to every LED (0..256, cycling with
// the music, jumping on beats and drops) — a scene wanting a fixed color writes (wanted - ghue) as its hue; and the
// white flash mixed into every LED (0..1)
static float ghue, flash;
static int show_cut = -1;  // < 0: no dissolve; 0..256: dissolve threshold (Scene A: L_n >= cut, Scene B: L_n < cut)
static const uint8_t *show_a_val;
// Which LEDs a render into v is for: with on, only those k where (unsigned)(L_n[k] - lo) < len (the rest show the other scene)
static inline void dissolve_range(const uint8_t *v, bool &on, int &lo, unsigned &len) {
  if (show_cut < 0) on = false, lo = 0, len = 256;
  else if (v == show_a_val) on = true, lo = show_cut, len = (unsigned)(256 - show_cut);
  else on = true, lo = 0, len = (unsigned)show_cut;
}

// ---------- Keyframes: n frames of w × h LEDs, two bytes each — a brightness and a tag (a part, a tone: the scene's) ----------
struct Keyframes {
  const uint8_t *data;
  uint16_t w, h, n;
};
struct KfBox {
  uint8_t x0, y0, x1, y1;  // x0 == 255: uncomputed, x0 == 254: empty
};
struct KfBoxSet {
  const uint8_t *data;
  uint16_t off, n;
};
#define KF_BOX_CAP 360
#define KF_POOL_CAP 11200  // internal DRAM pool for active pre-blended keyframe bboxes (fits pills drop + dissolve)
static KfBox kf_boxes[KF_BOX_CAP];
static KfBoxSet kf_bsets[12];
static int kf_bsets_n, kf_boxes_n;
static uint8_t kf_vpool[KF_POOL_CAP];  // pre-blended 8-bit brightness (with 1-px zero border)
static uint8_t kf_tpool[KF_POOL_CAP];  // dominant frame's tag (with 1-px zero border)
static int kf_pool_used;

static inline void kf_pool_reset() { kf_pool_used = 0; }

static KfBox kf_frame_box(const Keyframes &kf, int idx) {
  int off = -1;
  for (int i = 0; i < kf_bsets_n; i++)
    if (kf_bsets[i].data == kf.data) {
      off = kf_bsets[i].off;
      break;
    }
  if (off < 0 && kf_bsets_n < 12 && kf_boxes_n + kf.n <= KF_BOX_CAP) {
    off = kf_boxes_n;
    kf_bsets[kf_bsets_n++] = {kf.data, (uint16_t)off, kf.n};
    for (int i = 0; i < kf.n; i++) kf_boxes[off + i].x0 = 255;
    kf_boxes_n += kf.n;
  }
  if (off >= 0 && kf_boxes[off + idx].x0 != 255) return kf_boxes[off + idx];
  const uint8_t *fr = kf.data + (size_t)idx * kf.w * kf.h * 2;
  int x0 = kf.w, y0 = kf.h, x1 = -1, y1 = -1;
  for (int y = 0; y < kf.h; y++)
    for (int x = 0, o = y * kf.w * 2; x < kf.w; x++, o += 2)
      if (fr[o]) {
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        y1 = y;
      }
  KfBox b = x1 < 0 ? KfBox{254, 0, 0, 0} : KfBox{(uint8_t)x0, (uint8_t)y0, (uint8_t)x1, (uint8_t)y1};
  if (off >= 0) kf_boxes[off + idx] = b;
  return b;
}

static void kf_precache(const Keyframes &kf) {
  for (int i = 0; i < kf.n; i++) kf_frame_box(kf, i);
}

struct KfPair {  // pre-blended pair in internal DRAM (1-px zero border around lit bbox)
  const uint8_t *mv;
  const uint8_t *mt;
  float ox, oy;
  int lim_x8, lim_y8;  // (X - ox)*256 in [0, lim_x8), (Y - oy)*256 in [0, lim_y8)
  int w, h, stride;
};

static KfPair RAVE_IRAM kf_pair_box(const Keyframes &kf, int a, int b, float bl, int x0, int y0, int x1, int y1) {
  KfPair p = {nullptr, nullptr, 0, 0, 0, 0, kf.w, kf.h, 0};
  if (x1 < x0 || y1 < y0) return p;
  const int bw = x1 - x0 + 1, bh = y1 - y0 + 1, stride = bw + 2, need = stride * (bh + 2);
  if (kf_pool_used + need > KF_POOL_CAP) return p;  // (guard: never overflows)
  uint8_t *mv = kf_vpool + kf_pool_used;
  uint8_t *mt = kf_tpool + kf_pool_used;
  kf_pool_used += need;
  // Zero top and bottom 1-px borders
  memset(mv, 0, stride);
  memset(mv + (bh + 1) * stride, 0, stride);
  memset(mt, 0, stride);
  memset(mt + (bh + 1) * stride, 0, stride);
  const size_t sz = (size_t)kf.w * kf.h * 2;
  const uint8_t *f0 = kf.data + a * sz, *f1 = kf.data + b * sz;
  const uint8_t *ft = bl < 0.5f ? f0 : f1;
  const int bl8 = (int)(bl * 256.0f + 0.5f), ibl8 = 256 - bl8;
  const int rstep = kf.w * 2;
  if (a == b || bl8 <= 0 || bl8 >= 256) {
    const uint8_t *fs = (bl8 >= 256) ? f1 : f0;
    for (int y = 0; y < bh; y++) {
      const uint8_t *sr = fs + (y0 + y) * rstep + x0 * 2;
      uint8_t *dv = mv + (y + 1) * stride;
      uint8_t *dt = mt + (y + 1) * stride;
      dv[0] = 0, dv[bw + 1] = 0, dt[0] = 0, dt[bw + 1] = 0;
      for (int x = 0; x < bw; x++, sr += 2) {
        dv[x + 1] = sr[0];
        dt[x + 1] = sr[1];
      }
    }
  } else {
    for (int y = 0; y < bh; y++) {
      const int row_o = (y0 + y) * rstep + x0 * 2;
      const uint8_t *s0 = f0 + row_o, *s1 = f1 + row_o, *st = ft + row_o;
      uint8_t *dv = mv + (y + 1) * stride;
      uint8_t *dt = mt + (y + 1) * stride;
      dv[0] = 0, dv[bw + 1] = 0, dt[0] = 0, dt[bw + 1] = 0;
      for (int x = 0; x < bw; x++, s0 += 2, s1 += 2, st += 2) {
        dv[x + 1] = (uint8_t)((s0[0] * ibl8 + s1[0] * bl8 + 128) >> 8);
        dt[x + 1] = st[1];
      }
    }
  }
  p.mv = mv, p.mt = mt, p.ox = x0 - 0.5f, p.oy = y0 - 0.5f;
  p.lim_x8 = (bw + 1) << 8, p.lim_y8 = (bh + 1) << 8, p.stride = stride;
  return p;
}

static KfPair kf_pair_ab(const Keyframes &kf, int a, int b, float bl) {
  const KfBox ba = kf_frame_box(kf, a), bb = (a == b) ? ba : kf_frame_box(kf, b);
  int x0 = kf.w, y0 = kf.h, x1 = -1, y1 = -1;
  if (ba.x0 != 254) x0 = ba.x0, y0 = ba.y0, x1 = ba.x1, y1 = ba.y1;
  if (bb.x0 != 254) {
    if (bb.x0 < x0) x0 = bb.x0;
    if (bb.y0 < y0) y0 = bb.y0;
    if (bb.x1 > x1) x1 = bb.x1;
    if (bb.y1 > y1) y1 = bb.y1;
  }
  return kf_pair_box(kf, a, b, bl, x0, y0, x1, y1);
}

static inline KfPair kf_pair(const Keyframes &kf, float frame) {
  const float f = frame - kf.n * rfloor(frame / kf.n);
  const int a = (int)f % kf.n, b = (a + 1) % kf.n;
  return kf_pair_ab(kf, a, b, f - (int)f);
}

// The keyframe at (X, Y) in its own LED units (a LED's middle at x + 0.5): integer bilinear from DRAM cache
static inline void kf_at(const KfPair &p, float X, float Y, int &v, int &tag) {
  const float fx = X - p.ox, fy = Y - p.oy;
  if (fx < 0.0f || fy < 0.0f) {
    v = 0, tag = 0;
    return;
  }
  const int fx8 = (int)(fx * 256.0f), fy8 = (int)(fy * 256.0f);
  if (fx8 >= p.lim_x8 || fy8 >= p.lim_y8) {
    v = 0, tag = 0;
    return;
  }
  const int lx = fx8 >> 8, ly = fy8 >> 8;
  const int s = p.stride, o = ly * s + lx;
  const uint8_t *mv = p.mv + o;
  const int m00 = mv[0], m10 = mv[1], m01 = mv[s], m11 = mv[s + 1];
  if ((m00 | m10 | m01 | m11) == 0) {
    v = 0, tag = 0;
    return;
  }
  const int ax = fx8 & 255, ay = fy8 & 255;
  const int iax = 256 - ax, iay = 256 - ay;
  const int c00 = iax * iay * m00, c10 = ax * iay * m10, c01 = iax * ay * m01, c11 = ax * ay * m11;
  v = (c00 + c10 + c01 + c11) >> 16;
  const int q = c00 >= c10 && c00 >= c01 && c00 >= c11 ? 0 : c10 >= c01 && c10 >= c11 ? 1 : c01 >= c11 ? s : s + 1;
  tag = p.mt[o + q];
}

// ---------- A 5 × 7 font (rows, 5 bits, the left column the highest bit) and a heart (7 wide) ----------
static const char FONT_CH[] = " !%*+-./0123456789:?ABCDEFGHIJKLMNOPQRSTUVWXYZ^";  // '*' — a bullet, '^' — a degree sign
static const uint8_t FONT5[][7] = {
    {0, 0, 0, 0, 0, 0, 0},                       // ' '
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04},  // !
    {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03},  // %
    {0x00, 0x00, 0x0E, 0x0E, 0x0E, 0x00, 0x00},  // * (bullet)
    {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00},  // +
    {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00},  // -
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C},  // .
    {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10},  // /
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E},
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},
    {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00},  // :
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04},  // ?
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E},  // A B
    {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}, {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E},  // C D
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10},  // E F
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},  // G H
    {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C},  // I J
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F},  // K L
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11},  // M N
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10},  // O P
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11},  // Q R
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},  // S T
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04},  // U V
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}, {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11},  // W X
    {0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F},  // Y Z
    {0x0C, 0x12, 0x12, 0x0C, 0x00, 0x00, 0x00},  // ^ (degree)
};
static const uint8_t HEART7[7] = {0x36, 0x7F, 0x7F, 0x7F, 0x3E, 0x1C, 0x08};
static inline const uint8_t *font_glyph(char c) {
  if (c >= 'a' && c <= 'z') c -= 32;
  const char *p = strchr(FONT_CH, c);
  return p && c ? FONT5[p - FONT_CH] : FONT5[0];
}
static inline int text_width(const char *s, int scale = 1) { return (int)strlen(s) * 6 * scale - scale; }
// Rows of bits (w wide) at LED (x0, y0), each lit bit scale × scale LEDs; only rows j0..j1 are touched (a scene renders
// a band of rows at a time)
static __attribute__((noinline)) void bits_draw(uint8_t *v, uint8_t *h, const uint8_t *rows, int nrows, int w, int x0, int y0, int scale,
                      uint8_t bright, uint8_t hu, int j0, int j1) {
  for (int r = 0; r < nrows; r++)
    for (int c = 0; c < w; c++)
      if (rows[r] >> (w - 1 - c) & 1)
        for (int dy = 0; dy < scale; dy++) {
          const int y = y0 + r * scale + dy;
          if (y < j0 || y > j1 || y < 0 || y >= LG) continue;
          for (int dx = 0; dx < scale; dx++) {
            const int x = x0 + c * scale + dx;
            if ((unsigned)x < LG) v[y * LG + x] = bright, h[y * LG + x] = hu;
          }
        }
}
static __attribute__((noinline)) void text_draw(uint8_t *v, uint8_t *h, const char *s, int x0, int y0, uint8_t bright, uint8_t hu, int j0, int j1,
                      int scale = 1) {
  for (; *s; s++, x0 += 6 * scale) bits_draw(v, h, font_glyph(*s), 7, 5, x0, y0, scale, bright, hu, j0, j1);
}

// ---------- The background: heavy, shared by the scenes ----------
// Seven patterns; the music drives them hard: their brightness follows the bass and the kick, every 8 beats the pattern
// changes, a strong kick floods the whole panel with a color, a drop strobes it and jumps to another pattern; the
// treble throws sparkles over any of them. bg_step once a frame (the show calls it), bg_at per LED (a scene's render).
enum { BG_TUNNEL, BG_GRID, BG_RAYS, BG_RINGS, BG_CHECKER, BG_PLASMA, BG_SPECTRUM, BG_N };
static const char *const BG_NAMES[BG_N] = {"tunnel", "grid", "rays", "rings", "checker", "plasma", "spectrum"};
struct BgRing {
  float r, s;
  uint8_t h;
};
struct Bg {
  int mode, beats;
  float tun, tun3, tun7, rot;  // the flow outward (0..128; 3 and 7 times as fast — phases, 0..2π), the rays' turn (0..128)
  float pa, pb, ph;            // the plasma's two waves (0..2π), its hue (0..256)
  float amp, flood, strobe, rays_w;
  uint8_t flood_h, check;
  bool strobe_on;
  int strobe_f;
  BgRing rings[8];
  uint8_t spk[LN];  // the sparkles, fading
  float spk_owe;
  bool locked;      // a scene may hold one pattern (bg_lock)
};
static Bg BG;
static uint16_t bg_v[LN];  // precomputed background per LED: brightness * 64 (Q10.6)
static uint8_t bg_h[LN];   // precomputed background hue
static float bg_sqrt_d2[51];
static uint16_t bg_grid_v[51];
static uint8_t bg_grid_h[51];
static uint8_t bg_ray_on[256], bg_ray_h[256];
static float bg_si[LG], bg_sj[LG];
static float bg_sp_len[NB], bg_sp_k[NB];
static float bg_rr[8], bg_ra64[8], bg_rmin, bg_rmax;
static uint8_t bg_rh[8];
static int bg_rn;
static bool bg_has_spk;

static void bg_mode(int m) { BG.mode = m, BG.beats = 0; }
static void bg_lock(int m) { bg_mode(m), BG.locked = true; }  // (a scene's enter(): this pattern only, until it leaves)
static void bg_step(float dt) {
  // (each clock wraps where its picture repeats: a float that only grows moves in steps after a day and then stops)
  BG.pa = fmodf(BG.pa + 1.3f * dt, 2 * RPI), BG.pb = fmodf(BG.pb + 1.1f * dt, 2 * RPI), BG.ph = fmodf(BG.ph + 30 * dt, 256);
  const float flow = dt * (0.4f + 2.2f * A.E) + (A.beat ? 0.45f * A.beat_str : 0);
  BG.tun = fmodf(BG.tun + flow, 128), BG.tun3 = fmodf(BG.tun3 + 3 * flow, 2 * RPI), BG.tun7 = fmodf(BG.tun7 + 7 * flow, 2 * RPI);
  BG.rot = fmodf(BG.rot + dt * (0.15f + 0.9f * A.E) + (A.beat ? 0.08f * A.beat_str : 0), 128);
  BG.amp = rmin(225, 55 + 150 * A.BASS + 110 * A.K);
  BG.rays_w = 0.16f + 0.34f * A.BASS;
  BG.flood *= expf(-dt / 0.12f);
  if (A.beat) {
    BG.check ^= 1;
    for (int n = 0; n < 8; n++)  // a ring from the middle
      if (BG.rings[n].s <= 0.02f) {
        BG.rings[n] = {3, A.beat_str, (uint8_t)rrand()};
        break;
      }
    if (A.beat_str > 0.55f) BG.flood = rmax(BG.flood, 0.25f + 0.5f * A.beat_str), BG.flood_h = (uint8_t)rrand();
    if (!BG.locked && ++BG.beats >= 8) bg_mode((BG.mode + 1 + rrand() % (BG_N - 1)) % BG_N);
  }
  if (A.drop) {
    BG.strobe = 0.5f, BG.flood = 1, BG.flood_h = (uint8_t)rrand();
    if (!BG.locked) bg_mode((BG.mode + 1 + rrand() % (BG_N - 1)) % BG_N);
  }
  if (BG.strobe > 0) BG.strobe -= dt, BG.strobe_on = (++BG.strobe_f / 3) & 1;
  else BG.strobe_on = false;
  for (auto &r : BG.rings)
    if (r.s > 0.02f) r.r += (22 + 22 * A.E) * dt, r.s = r.r > 36 ? 0 : r.s * expf(-dt / 1.0f);
  if (bg_has_spk) {
    const int keep = (int)(256 * expf(-dt / 0.12f));
    uint8_t any = 0;
    for (int k = 0; k < LN; k++) any |= (BG.spk[k] = BG.spk[k] * keep >> 8);
    bg_has_spk = any != 0;
  }
  BG.spk_owe += A.TREB * A.TREB * 320 * dt;
  for (; BG.spk_owe >= 1; BG.spk_owe -= 1) BG.spk[rrand() % LN] = 255, bg_has_spk = true;

  // Per-frame lookup tables for the active background mode (once a frame instead of per LED)
  const float amp = BG.amp;
  switch (BG.mode) {
    case BG_GRID:
      for (int d2 = 0; d2 <= 50; d2++) {
        const float cd = bg_sqrt_d2[d2];
        const float l = 0.5f + 0.5f * rsin(cd * 1.1f - BG.tun7);
        bg_grid_v[d2] = (uint16_t)((0.15f + 0.85f * l * l) * amp * 64.0f);
        bg_grid_h[d2] = (uint8_t)(int)(cd * 20.0f);
      }
      break;
    case BG_RAYS: {
      const float r2 = BG.rot * 2.0f, rw = BG.rays_w;
      for (int a = 0; a < 256; a++) {
        const float x = a * (12.0f / 256.0f) + r2;
        const int fl = rfloor(x);
        bg_ray_on[a] = (x - fl) < rw ? 1 : 0;
        bg_ray_h[a] = (uint8_t)(fl * 21);
      }
      break;
    }
    case BG_RINGS: {
      int rn = 0;
      float rmin_v = 1e9f, rmax_v = -1e9f;
      for (const auto &r : BG.rings)
        if (r.s > 0.02f) {
          bg_rr[rn] = r.r;
          bg_ra64[rn] = r.s * (90.0f + amp) * (1.0f - r.r * (1.0f / 40.0f)) * 64.0f;
          bg_rh[rn] = r.h;
          if (r.r - 2.2f < rmin_v) rmin_v = r.r - 2.2f;
          if (r.r + 2.2f > rmax_v) rmax_v = r.r + 2.2f;
          rn++;
        }
      bg_rn = rn, bg_rmin = rmin_v, bg_rmax = rmax_v;
      break;
    }
    case BG_PLASMA:
      for (int i = 0; i < LG; i++) {
        bg_si[i] = rsin(i * 0.23f + BG.pa);
        bg_sj[i] = rsin(i * 0.19f - BG.pb);
      }
      break;
    case BG_SPECTRUM:
      for (int b = 0; b < NB; b++) {
        const float len = 3.0f + A.lvl[b] * 30.0f;
        bg_sp_len[b] = len;
        bg_sp_k[b] = amp * 0.65f * 64.0f / len;
      }
      break;
    default: break;
  }
}

// Fill the shared background buffer for rows j0..j1 once per frame (reused by both scenes during a dissolve)
static void RAVE_IRAM bg_fill(int j0, int j1) {
  const float amp = BG.amp;
  switch (BG.mode) {
    case BG_TUNNEL: {
      const int32_t tun12 = (int32_t)(BG.tun * 4096.0f + 0.5f);
      const int32_t amp_k = (int32_t)(amp * 64.0f * (4096.0f / 1556.48f) + 0.5f);
      for (int j = j0; j <= j1; j++) {
        const uint16_t *qrow = Q_rid + (j < 33 ? j : 65 - j) * 33;
        const int i0 = row_i0[j], i1 = row_i1[j];
        int k = j * LG + i0;
        for (int i = i0; i <= i1; i++, k++) {
          const int rid = qrow[i < 33 ? i : 65 - i];
          const int32_t q12 = (int32_t)R_cs_q[rid] - tun12;
          const int32_t f12 = q12 & 4095;
          if (f12 < 1557) {
            const int32_t iq = q12 >> 12;
            const int sh = R_cs_h[rid];
            bg_v[k] = (uint16_t)(((1557 - f12) * amp_k) >> 12);
            bg_h[k] = (uint8_t)(iq * 22 + (sh & 127) + ((iq < 0 && (sh & 128)) ? 1 : 0));
          } else {
            bg_v[k] = 0, bg_h[k] = 0;
          }
        }
      }
      break;
    }
    case BG_GRID: {
      const int k0 = j0 * LG, kn = (j1 - j0 + 1) * LG;
      memset(bg_v + k0, 0, kn * sizeof(uint16_t));
      memset(bg_h + k0, 0, kn);
      const int p0 = L_plus_row[j0], p1 = L_plus_row[j1 + 1];
      for (int p = p0; p < p1; p++) {
        const int k = L_plus_list[p].k, d2 = L_plus_list[p].d2;
        bg_v[k] = bg_grid_v[d2], bg_h[k] = bg_grid_h[d2];
      }
      break;
    }
    case BG_RAYS: {
      const float amp45 = amp * 0.45f * 64.0f, amp55 = amp * (0.55f / 30.0f) * 64.0f, amp100 = amp * 64.0f;
      for (int j = j0; j <= j1; j++) {
        const int i0 = row_i0[j], i1 = row_i1[j];
        int k = j * LG + i0;
        for (int i = i0; i <= i1; i++, k++) {
          const int a = L_a[k];
          if (bg_ray_on[a]) {
            const float r = L_r[k];
            bg_v[k] = (uint16_t)(r >= 30.0f ? amp100 : amp45 + r * amp55);
            bg_h[k] = bg_ray_h[a];
          } else {
            bg_v[k] = 0, bg_h[k] = 0;
          }
        }
      }
      break;
    }
    case BG_RINGS: {
      const int rn = bg_rn;
      if (!rn) {
        const int k0 = j0 * LG, kn = (j1 - j0 + 1) * LG;
        memset(bg_v + k0, 0, kn * sizeof(uint16_t));
        memset(bg_h + k0, 0, kn);
        break;
      }
      const float rmin_v = bg_rmin, rmax_v = bg_rmax;
      for (int j = j0; j <= j1; j++) {
        const int i0 = row_i0[j], i1 = row_i1[j];
        int k = j * LG + i0;
        for (int i = i0; i <= i1; i++, k++) {
          const float r = L_r[k];
          if (r < rmin_v || r > rmax_v) {
            bg_v[k] = 0, bg_h[k] = 0;
            continue;
          }
          float best = 0;
          int bh = 0;
          for (int m = 0; m < rn; m++) {
            const float e = fabsf(r - bg_rr[m]);
            if (e < 2.2f) {
              const float x = (1.0f - e * (1.0f / 2.2f)) * bg_ra64[m];
              if (x > best) best = x, bh = bg_rh[m] + (int)(r * 3.0f);
            }
          }
          bg_v[k] = (uint16_t)best, bg_h[k] = (uint8_t)bh;
        }
      }
      break;
    }
    case BG_CHECKER: {
      static const uint8_t div6[66] = {0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3,
                                       3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 7, 7,
                                       7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 9, 9, 9, 9, 9, 9, 10, 10, 10, 10, 10, 10};
      const uint16_t von = (uint16_t)(amp * (0.3f + 0.7f * A.K) * 64.0f);
      const uint16_t voff = (uint16_t)(amp * 0.05f * 64.0f);
      const int chk = BG.check;
      for (int j = j0; j <= j1; j++) {
        const int cj = div6[j], hbase = cj * 35, cjc = cj + chk;
        const int i0 = row_i0[j], i1 = row_i1[j];
        int k = j * LG + i0;
        for (int i = i0; i <= i1; i++, k++) {
          const int ci = div6[i];
          bg_v[k] = ((ci + cjc) & 1) ? von : voff;
          bg_h[k] = (uint8_t)(ci * 20 + hbase);
        }
      }
      break;
    }
    case BG_PLASMA: {
      const float k_r = 0.35f * (1024.0f / (2.0f * RPI));
      const float r_off = 1024.0f - BG.tun3 * (1024.0f / (2.0f * RPI));
      const float amp64 = amp * 64.0f, ph = BG.ph;
      for (int j = j0; j <= j1; j++) {
        const float sj = bg_sj[j] + 3.0f;
        const int i0 = row_i0[j], i1 = row_i1[j];
        int k = j * LG + i0;
        for (int i = i0; i <= i1; i++, k++) {
          const int idx = (int)(L_r[k] * k_r + r_off) & 1023;
          const float x = (sj + bg_si[i] + SIN_T[idx]) * (1.0f / 6.0f);
          bg_v[k] = (uint16_t)(amp64 * x * x);
          bg_h[k] = (uint8_t)(int)(x * 160.0f + ph);
        }
      }
      break;
    }
    case BG_SPECTRUM: {
      const float amp35 = amp * 0.35f * 64.0f;
      for (int j = j0; j <= j1; j++) {
        const int i0 = row_i0[j], i1 = row_i1[j];
        int k = j * LG + i0;
        for (int i = i0; i <= i1; i++, k++) {
          const int b = L_spec_b[L_a[k]];
          const float r = L_r[k];
          if (r < bg_sp_len[b]) {
            bg_v[k] = (uint16_t)(amp35 + r * bg_sp_k[b]);
            bg_h[k] = (uint8_t)(b * 8);
          } else {
            bg_v[k] = 0, bg_h[k] = 0;
          }
        }
      }
      break;
    }
  }
  if (bg_has_spk) {
    for (int j = j0; j <= j1; j++) {
      const int i0 = row_i0[j], i1 = row_i1[j];
      int k = j * LG + i0;
      for (int i = i0; i <= i1; i++, k++) {
        const uint16_t sv = (uint16_t)BG.spk[k] << 6;
        if (sv > bg_v[k]) bg_v[k] = sv, bg_h[k] = L_n[k];
      }
    }
  }
  if (BG.flood > 0.02f) {
    const float f60 = BG.flood * 200.0f * 0.6f * 64.0f, f40 = BG.flood * 200.0f * (0.4f / 32.0f) * 64.0f;
    const float f100 = BG.flood * 200.0f * 64.0f;
    const int fh = BG.flood_h;
    for (int j = j0; j <= j1; j++) {
      const int i0 = row_i0[j], i1 = row_i1[j];
      int k = j * LG + i0;
      for (int i = i0; i <= i1; i++, k++) {
        const float r = L_r[k];
        const uint16_t fv = (uint16_t)(r >= 32.0f ? f100 : f60 + r * f40);
        if (fv > bg_v[k]) bg_v[k] = fv, bg_h[k] = (uint8_t)(fh + (int)(r * 2.0f));
      }
    }
  }
  if (BG.strobe_on) {
    const uint16_t sv = 235 * 64;
    for (int j = j0; j <= j1; j++) {
      const int i0 = row_i0[j], i1 = row_i1[j];
      int k = j * LG + i0;
      for (int i = i0; i <= i1; i++, k++)
        if (bg_v[k] < sv) bg_v[k] = sv;
    }
  }
}

// The background at LED k (already filled for this half by show_render -> bg_fill)
static inline void bg_at(int k, int, int, float &v, int &h) {
  v = bg_v[k] * (1.0f / 64.0f);
  h = bg_h[k];
}

// ---------- The motif's distortion: what a scene's main picture goes through ----------
// The bass sways its rows like a flag; a beat tears it into glitch slices; the kick bulges its middle like a fisheye and
// splits off two ghost copies in other hues; a strong beat scatters its LEDs; a drop twists it like a whirlpool, all at
// once. warp_step once a frame (the show), warp_uv per LED: where to sample the motif for this LED (u, w → su, sw).
struct Warp {
  float wave_ph, glitch, bulge, twist, scatter, split, drop_env;
  float twist_k, sc_k;
  uint8_t flags;    // bit 0: bulge, bit 1: twist, bit 2: scatter
  float roff[LG];   // each row's sideways shift (the wave and the glitch)
  int8_t slice[LG]; // the glitch's slices at full strength
};
static Warp W;
static void warp_slices(float str) {
  memset(W.slice, 0, sizeof W.slice);
  const int n = 2 + rrand() % 4;
  for (int s = 0; s < n; s++) {
    const int y0 = rrand() % LG, hgt = 2 + rrand() % 6, off = (int)((2 + rrand() % 8) * (0.5f + str)) * (rrand() & 1 ? 1 : -1);
    for (int y = y0; y < y0 + hgt && y < LG; y++) W.slice[y] = off;
  }
  W.glitch = 1;
}
static void warp_step(float dt) {
  W.glitch *= expf(-dt / 0.14f), W.scatter *= expf(-dt / 0.09f), W.drop_env *= expf(-dt / 0.6f);
  if (A.beat && A.beat_str > 0.35f) {
    warp_slices(A.beat_str);
    if (A.beat_str > 0.7f) W.scatter = rmax(W.scatter, 2.5f * A.beat_str);
  }
  if (A.drop) W.drop_env = 1, W.scatter = 5, warp_slices(1);
  W.wave_ph = fmodf(W.wave_ph + dt * (4 + 8 * A.E), 2 * RPI);
  const float wa = 0.3f + 2.0f * A.BASS + 1.5f * W.drop_env;
  for (int j = 0; j < LG; j++) W.roff[j] = wa * rsin(j * 0.33f + W.wave_ph) + W.slice[j] * W.glitch;
  W.bulge = 0.45f * A.K + 0.35f * W.drop_env;
  W.twist = 0.12f * A.E + 1.1f * W.drop_env;
  W.split = 2.6f * A.K + 3 * W.drop_env;
  W.twist_k = W.twist * 512.0f;
  W.sc_k = W.scatter * (1.0f / 128.0f);
  W.flags = (W.bulge > 0.01f ? 1 : 0) | (W.twist > 0.01f ? 2 : 0) | (W.scatter > 0.05f ? 4 : 0);
  if (W.flags & 3) {
    const float bulge = W.bulge, tk = W.twist_k;
    const bool b_on = (W.flags & 1) != 0, t_on = (W.flags & 2) != 0;
    for (int rid = 0; rid < r_n; rid++) {
      const float q = R_q[rid];
      const float f = b_on ? (1.0f - bulge * (1.0f - q * q)) : 1.0f;
      if (t_on) {
        const int idx = (int)(tk * (1.0f - q)) & 1023;
        W_mat[rid] = {f * SIN_T[idx + 256], f * SIN_T[idx]};
      } else {
        W_mat[rid] = {f, 0.0f};
      }
    }
  }
}
static inline void warp_uv(int k, int j, float u, float w, float &su, float &sw) {
  float x = u + W.roff[j], y = w;
  const uint8_t fl = W.flags;
  if (fl) {
    if (fl & 3) {
      const int i = k - j * LG;
      const int qj = j < 33 ? j : 65 - j, qi = i < 33 ? i : 65 - i;
      const WMat &m = W_mat[Q_rid[qj * 33 + qi]];
      if (fl & 2) {
        const float nx = x * m.fc - y * m.fs;
        y = x * m.fs + y * m.fc, x = nx;
      } else {
        x *= m.fc, y *= m.fc;
      }
    }
    if (fl & 4) x += (L_n[k] - 128) * W.sc_k, y += (L_n2[k] - 128) * W.sc_k;
  }
  su = x, sw = y;
}
static inline void kf_at_row(const KfPair &p, float fx, int row_o, int ay, int iay, int &v, int &tag) {
  if (fx < 0.0f) {
    v = 0, tag = 0;
    return;
  }
  const int fx8 = (int)(fx * 256.0f);
  if (fx8 >= p.lim_x8) {
    v = 0, tag = 0;
    return;
  }
  const int lx = fx8 >> 8, s = p.stride, o = row_o + lx;
  const uint8_t *mv = p.mv + o;
  const int m00 = mv[0], m10 = mv[1], m01 = mv[s], m11 = mv[s + 1];
  if ((m00 | m10 | m01 | m11) == 0) {
    v = 0, tag = 0;
    return;
  }
  const int ax = fx8 & 255, iax = 256 - ax;
  const int c00 = iax * iay * m00, c10 = ax * iay * m10, c01 = iax * ay * m01, c11 = ax * ay * m11;
  v = (c00 + c10 + c01 + c11) >> 16;
  const int q = c00 >= c10 && c00 >= c01 && c00 >= c11 ? 0 : c10 >= c01 && c10 >= c11 ? 1 : c01 >= c11 ? s : s + 1;
  tag = p.mt[o + q];
}

// A keyframe motif filling the panel (its middle on the panel's middle, zoom 1 — its LEDs one to one) at LED k, through
// the warp: v, tag; where it is dark, its ghosts: gv (0 — none) and gside (−1 left copy, +1 right copy)
static inline void motif_at(const KfPair &p, float zoom, int k, int j, float u, float w, int &v, int &tag, int &gv,
                            int &gtag, int &gside) {
  float su, sw;
  warp_uv(k, j, u, w, su, sw);
  const float iz = 1.0f / zoom, cx = p.w * 0.5f, cy = p.h * 0.5f;
  const float fy = cy + sw * iz - p.oy;
  gv = 0, gside = 0;
  if (fy < 0.0f) {
    v = 0, tag = 0;
    return;
  }
  const int fy8 = (int)(fy * 256.0f);
  if (fy8 >= p.lim_y8) {
    v = 0, tag = 0;
    return;
  }
  const int ly = fy8 >> 8, ay = fy8 & 255, iay = 256 - ay, row_o = ly * p.stride;
  const float fx = cx + su * iz - p.ox;
  kf_at_row(p, fx, row_o, ay, iay, v, tag);
  if (W.split > 0.4f && v < 40) {
    const float ds = W.split * iz;
    int a, t;
    kf_at_row(p, fx - ds, row_o, ay, iay, a, t);
    if (a > 30) gv = a, gtag = t, gside = -1;
    else {
      kf_at_row(p, fx + ds, row_o, ay, iay, a, t);
      if (a > 30) gv = a, gtag = t, gside = 1;
    }
  }
}
// One LED: the motif (fv, fh) over the background (bv, bh) — the motif covers it by its own brightness
static inline void put(uint8_t *v, uint8_t *h, int k, float bv, int bh, float fv, int fh) {
  if (fv <= 0.0f) {
    v[k] = clamp8(bv), h[k] = (uint8_t)bh;
    return;
  }
  if (fv >= 40.0f) {
    v[k] = clamp8(fv), h[k] = (uint8_t)fh;
    return;
  }
  const float al = fv * (1.0f / 40.0f), out = rmax(fv, bv * (1.0f - al));
  v[k] = clamp8(out), h[k] = (uint8_t)(fv > 20.0f ? fh : bh);
}

// ---------- Scenes ----------
// enter() — it comes on screen; step(dt) — once a frame while on screen (all its state changes here); render(v, h, j0,
// j1) — fill rows j0..j1 (every LED on the glass in them, nothing else, no state changes: the board renders the top
// and the bottom half on its two cores at once)
struct Scene {
  const char *name;
  void (*enter)();
  void (*step)(float dt);
  void (*render)(uint8_t *v, uint8_t *h, int j0, int j1);
  bool no_bg = false;  // it never asks bg_at: the shared background isn't drawn for it (it saves ~0.5 ms)
};

static void rave_init() {
  for (int k = 0; k < 1024; k++) SIN_T[k] = sinf(k * (2 * RPI / 1024));
  for (int k = 0; k < 256; k++) SIN_T[1024 + k] = SIN_T[k];
  for (int d2 = 0; d2 <= 50; d2++) bg_sqrt_d2[d2] = sqrtf((float)d2);
  for (int a = 0; a < 256; a++) {
    const int m = a < 128 ? a : 255 - a;
    L_spec_b[a] = (uint8_t)((m * NB) >> 7);
  }
  // 8-fold symmetric radial tables for warp_uv and BG_TUNNEL
  r_n = 0;
  memset(Q_rid, 0, sizeof Q_rid);
  for (int aj = 0; aj < 33; aj++) {
    for (int ai = aj; ai < 33; ai++) {
      const float au = fabsf(ai + 0.5f - LMID), aw = fabsf(aj + 0.5f - LMID);
      if (au * au + aw * aw > LRAD * LRAD) continue;
      const int rid = r_n < R_CAP ? r_n++ : R_CAP - 1;
      Q_rid[aj * 33 + ai] = (uint16_t)rid;
      Q_rid[ai * 33 + aj] = (uint16_t)rid;
      R_q[rid] = sqrtf(au * au + aw * aw) * (1.0f / LRAD);
      const float cs = rmin(rmax(au, aw / 3), rmax(au / 3, aw));
      R_cs_q[rid] = (uint16_t)(cs * (4096.0f / 2.6f) + 0.5f);
      const float cs2 = cs * 2.0f;
      const int cs2i = (int)cs2;
      R_cs_h[rid] = (uint8_t)(cs2i | (cs2 > (float)cs2i ? 0x80 : 0));
    }
  }
  uint32_t s = 0x9E3779B9;
  int pn = 0;
  for (int j = 0; j < LG; j++) {
    row_i0[j] = LG, row_i1[j] = -1;
    L_plus_row[j] = (uint16_t)pn;
    for (int i = 0; i < LG; i++) {
      const int k = j * LG + i;
      const float u = i + 0.5f - LMID, w = j + 0.5f - LMID;
      const bool on_glass = (u * u + w * w <= LRAD * LRAD);
      if (on_glass) {
        if (row_i0[j] > i) row_i0[j] = i;
        row_i1[j] = i;
      }
      L_r[k] = sqrtf(u * u + w * w);
      float a = atan2f(u, -w) / (2 * RPI);
      L_a[k] = (uint8_t)((int)rfloor((a < 0 ? a + 1 : a) * 256) & 255);
      s ^= s << 13, s ^= s >> 17, s ^= s << 5, L_n[k] = s >> 24;
      s ^= s << 13, s ^= s >> 17, s ^= s << 5, L_n2[k] = s >> 24;
      const int gi = i + 41, gj = j + 41, ci = gi / 7, cj = gj / 7, a7 = gi - ci * 7 - 3, b7 = gj - cj * 7 - 3;
      const bool is_plus = (a7 == 0 && b7 >= -2 && b7 <= 2) || (b7 == 0 && a7 >= -2 && a7 <= 2);
      if (on_glass && is_plus && pn < 700) {
        const int d2 = (ci - 10) * (ci - 10) + (cj - 10) * (cj - 10);
        L_plus_list[pn++] = {(uint16_t)k, (uint8_t)d2};
      }
    }
  }
  L_plus_row[LG] = (uint16_t)pn;
  for (int hh = 0; hh < 256; hh++) {
    const float x = hh / 256.0f * 6, f = x - (int)x, q = 1 - f;
    float r, g, b;
    switch ((int)x % 6) {
      case 0: r = 1, g = f, b = 0; break;
      case 1: r = q, g = 1, b = 0; break;
      case 2: r = 0, g = 1, b = f; break;
      case 3: r = 0, g = q, b = 1; break;
      case 4: r = f, g = 0, b = 1; break;
      default: r = 1, g = 0, b = q; break;
    }
    hpal[hh][0] = 255 * r, hpal[hh][1] = 255 * g, hpal[hh][2] = 255 * b;
  }
}

// An LED's color: hue + the cycling hue, brightness v, a white flash mixed in (fl 0..256)
static inline void rave_rgb(int v, int hu, int gh, int fl, int &r, int &g, int &b) {
  const uint8_t *p = hpal[(hu + gh) & 255];
  r = p[0] * v >> 8, g = p[1] * v >> 8, b = p[2] * v >> 8;
  if (fl) r += (v - r) * fl >> 8, g += (v - g) * fl >> 8, b += (v - b) * fl >> 8;
}
