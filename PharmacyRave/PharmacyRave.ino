// PharmacyRave — a music-reactive "European pharmacy sign" for the round Waveshare ESP32-S3-Touch-AMOLED-1.43C, on
// PopkaStudio's lib/Halo. The whole round screen is an LED dot-matrix (66 × 66 dots, 7 px apart; the dark ones show as
// a faint grid, as on a real panel), the colors cycle with the music. Scenes change by themselves (16 beats or
// 30 s) and dissolve into each other; a tap or BOOT — the next one. SCENES.md: how to add one.
//
// This file is only the board: the LEDs' dots on the AMOLED, the microphones, the two cores, the serial commands. The
// show itself (rave.h, rave_audio.h, rave_show.h, scene_*.h) is plain C++ — tools/rave_sim.cpp runs it on a computer.
// Serial (115200): "scene N|name", "auto" (switching on/off), "bg N", "dbg", "beats", "perf", "bench"; Halo's own ("shot" …).

#include <Halo.h>
#include <soc/rtc.h>
#include "rave.h"
#include "rave_audio.h"
#include "scenes.h"
#include "rave_show.h"

#define LP 7    // the LEDs' pitch, px
#define LOFF 2  // the first cell's left / top pixel: (466 − 66·7) / 2
static uint16_t col[LN][3];  // each LED's color at its dot's three levels (dim edge, edge, middle), display order
static uint16_t OFF_C[3];    // a dark LED: a faint grey dot
static DRAM_ATTR const uint8_t SPR[5][5] = {{0, 1, 2, 1, 0}, {1, 3, 3, 3, 1}, {2, 3, 3, 3, 2}, {1, 3, 3, 3, 1}, {0, 1, 2, 1, 0}};
static DRAM_ATTR uint32_t lut_r01[256], lut_g01[256], lut_b01[256];
static DRAM_ATTR uint16_t lut_r2[256], lut_g2[256], lut_b2[256];
static DRAM_ATTR uint8_t hpal4[256][4];  // 4-byte aligned copy of hpal for single-cycle indexing

static void compose_init() {
  for (int x = 0; x < 256; x++) {
    const uint32_t x1 = (uint32_t)(x * 150 >> 8), x0 = (uint32_t)(x * 60 >> 8);
    lut_r2[x] = halo_565((uint32_t)x << 16);
    lut_g2[x] = halo_565((uint32_t)x << 8);
    lut_b2[x] = halo_565((uint32_t)x);
    lut_r01[x] = (uint32_t)halo_565(x0 << 16) | ((uint32_t)halo_565(x1 << 16) << 16);
    lut_g01[x] = (uint32_t)halo_565(x0 << 8) | ((uint32_t)halo_565(x1 << 8) << 16);
    lut_b01[x] = (uint32_t)halo_565(x0) | ((uint32_t)halo_565(x1) << 16);
    hpal4[x][0] = hpal[x][0], hpal4[x][1] = hpal[x][1], hpal4[x][2] = hpal[x][2], hpal4[x][3] = 0;
  }
}

static void HALO_HOT compose_rows(int j0, int j1) {  // val/hue → the dots' colors
  const int gh = (int)ghue & 255, fl = (int)(flash * 256);
  const uint16_t off0 = OFF_C[0], off1 = OFF_C[1], off2 = OFF_C[2];
  if (!fl) {
    for (int j = j0; j <= j1; j++) {
      const int i0 = row_i0[j], i1 = row_i1[j];
      const int base = j * LG;
      const uint8_t *vp = val + base + i0, *hp = hue + base + i0;
      uint16_t *c = col[base + i0];
      for (int i = i0; i <= i1; i++, vp++, hp++, c += 3) {
        const int v = *vp;
        if (v < 8) {
          c[0] = off0, c[1] = off1, c[2] = off2;
          continue;
        }
        const uint8_t *p = hpal4[(*hp + gh) & 255];
        const int r = p[0] * v >> 8, g = p[1] * v >> 8, b = p[2] * v >> 8;
        const uint32_t c01 = lut_r01[r] | lut_g01[g] | lut_b01[b];
        c[0] = (uint16_t)c01, c[1] = (uint16_t)(c01 >> 16), c[2] = lut_r2[r] | lut_g2[g] | lut_b2[b];
      }
    }
  } else {
    for (int j = j0; j <= j1; j++) {
      const int i0 = row_i0[j], i1 = row_i1[j];
      const int base = j * LG;
      const uint8_t *vp = val + base + i0, *hp = hue + base + i0;
      uint16_t *c = col[base + i0];
      for (int i = i0; i <= i1; i++, vp++, hp++, c += 3) {
        const int v = *vp;
        if (v < 8) {
          c[0] = off0, c[1] = off1, c[2] = off2;
          continue;
        }
        const uint8_t *p = hpal4[(*hp + gh) & 255];
        int r = p[0] * v >> 8, g = p[1] * v >> 8, b = p[2] * v >> 8;
        r += (v - r) * fl >> 8, g += (v - g) * fl >> 8, b += (v - b) * fl >> 8;
        const uint32_t c01 = lut_r01[r] | lut_g01[g] | lut_b01[b];
        c[0] = (uint16_t)c01, c[1] = (uint16_t)(c01 >> 16), c[2] = lut_r2[r] | lut_g2[g] | lut_b2[b];
      }
    }
  }
}

static void HALO_HOT draw() {
  const int y_end = hb.y + hb.rows;
  int y = hb.y < LOFF ? LOFF : hb.y;
  if (y >= y_end) return;
  const int x0 = hb.x0, x1 = hb.x1;
  const int ia_x = x0 >= 8 ? (x0 - 1) / LP : 0;
  const int ib_x = x1 >= 3 ? (x1 - 3) / LP : -1;
  if (ia_x > ib_x) return;
  const int ia_in_x = (x0 + 3) / LP;
  const int ib_in_x = x1 >= 7 ? x1 / LP - 1 : -1;
  const int cy0 = y - LOFF;
  int j = cy0 / LP, rem = cy0 - j * LP;
  uint16_t *row = halo_row(y);
  const int stride = hb.w;
  for (; y < y_end && j < LG; y++, row += stride) {
    const int sr = rem - 1;
    if (++rem == LP) rem = 0, j++;
    if ((unsigned)sr > 4) continue;
    const int rj = rem == 0 ? j - 1 : j;
    const int ia = ia_x > row_i0[rj] ? ia_x : row_i0[rj];
    const int ib = ib_x < row_i1[rj] ? ib_x : row_i1[rj];
    if (ia > ib) continue;
    const int ia_in = ia > ia_in_x ? ia : ia_in_x;
    const int ib_in = ib < ib_in_x ? ib : ib_in_x;
    const uint16_t *col_row = col[rj * LG];
    auto draw_clipped = [&](int i) {
      const uint16_t *c = col_row + i * 3;
      const int x = (LOFF + 1) + i * LP;
      const uint8_t *spr = SPR[sr];
      for (int q = 0; q < 5; q++) {
        const int l = spr[q], xx = x + q;
        if (l && xx >= x0 && xx <= x1) row[xx] = c[l - 1];
      }
    };
    if (ia_in > ib_in) {
      for (int i = ia; i <= ib; i++) draw_clipped(i);
    } else {
      if (ia < ia_in) draw_clipped(ia);
      uint16_t *p = row + (LOFF + 1) + ia_in * LP;
      const uint16_t *c = col_row + ia_in * 3;
      const int n = ib_in - ia_in + 1;
      if (sr == 0 || sr == 4) {
        for (int k = 0; k < n; k++, p += LP, c += 3) {
          const uint16_t c0 = c[0], c1 = c[1];
          p[1] = c0, p[2] = c1, p[3] = c0;
        }
      } else if (sr == 2) {
        for (int k = 0; k < n; k++, p += LP, c += 3) {
          const uint16_t c1 = c[1], c2 = c[2];
          p[0] = c1, p[1] = c2, p[2] = c2, p[3] = c2, p[4] = c1;
        }
      } else {
        for (int k = 0; k < n; k++, p += LP, c += 3) {
          const uint16_t c0 = c[0], c2 = c[2];
          p[0] = c0, p[1] = c2, p[2] = c2, p[3] = c2, p[4] = c0;
        }
      }
      if (ib > ib_in) draw_clipped(ib);
    }
  }
}

// ---------- Core 0 overlaps bg_fill() with Core 1's scene step(), then both cores render & compose their halves ----------
static SemaphoreHandle_t w_bg_go, w_bg_top, w_rnd_go, w_done;
static volatile bool w_do_bg;
static void render_worker(void *) {
  for (;;) {
    xSemaphoreTake(w_bg_go, portMAX_DELAY);
    if (w_do_bg) {
      bg_fill(0, LG / 2 - 1);
      xSemaphoreGive(w_bg_top);
      bg_fill(LG / 2, LG - 1);
    }
    xSemaphoreTake(w_rnd_go, portMAX_DELAY);
    show_render(LG / 2, LG - 1, false);
    compose_rows(LG / 2, LG - 1);
    xSemaphoreGive(w_done);
  }
}

// What the board never uses, off (each microphone start powers it up again): the ES8311 — the speaker's codec (0x18; as
// Espressif's es8311_suspend) — and the ES7210's channels 3 and 4 (0x40): the board has two microphones, on 1 and 2.
// Measured: 56 and 32 mW. For a sound from the speaker, leave the ES8311 alone
static void audio_codecs_trim() {
  static HaloI2c es_dev, adc_dev;
  if (!es_dev) es_dev = halo_i2c(0x18);
  if (es_dev) {
    static const uint8_t es_down[][2] = {
        {0x32, 0x00}, {0x17, 0x00}, {0x0E, 0xFF}, {0x12, 0x02}, {0x14, 0x00}, {0x0D, 0xFA},
        {0x15, 0x00}, {0x02, 0x10}, {0x00, 0x00}, {0x00, 0x1F}, {0x01, 0x30}, {0x01, 0x00},
        {0x45, 0x00}, {0x0D, 0xFC}, {0x02, 0x00},
    };
    for (const auto &r : es_down) halo_i2c_write(es_dev, r[0], r[1]);
  }
  if (!adc_dev) adc_dev = halo_i2c(0x40);
  if (adc_dev) {
    static const uint8_t adc_trim[][2] = {
        {0x45, 0x00}, {0x46, 0x00},  // MIC3/4 PGA off
        {0x49, 0xFF}, {0x4A, 0xFF},  // MIC3/4 power down
        {0x4C, 0xFF}, {0x42, 0x00},  // MIC3/4 analog/ADC/bias power down
        {0x01, 0x34},                // clock gate: MASTER_CLK_OFF | ADC34_MCLK_OFF | ANA34_CLK_OFF
    };
    for (const auto &r : adc_trim) halo_i2c_write(adc_dev, r[0], r[1]);
  }
}

static volatile bool mic_ok;
static volatile uint32_t mic_at;  // when to start the microphones (update does it: the first frame, then again if they fail)
// The microphones' samples are read and analysed by a task on core 0 as they come, in the gaps while a frame is drawn
// and sent — not in update, where it cost ~1.5 ms a frame. update takes what was heard (audio_frame) under the lock.
static SemaphoreHandle_t au_mx;
#ifdef RAVE_BENCH  // (build.sh --bench) the test track from flash in place of what the microphones hear: silent, the same each time.
// "benchgo NAME" — that scene, held, "benchgo show" — the whole show: from the track's start, the random numbers too
extern "C" {
extern const int16_t bench_pcm[];
extern const uint8_t bench_pcm_end[];
}
asm(".section .rodata.bench_pcm,\"a\"\n"
    ".balign 4\n"
    "bench_pcm:\n"
    ".incbin \"bench_track.raw\"\n"
    "bench_pcm_end:\n"
    ".previous\n");
static uint32_t bench_pos;
static volatile int cmd_benchgo = -1;
static uint32_t bench_len() { return (uint32_t)(bench_pcm_end - (const uint8_t *)bench_pcm) / 2; }
#endif
static void audio_task(void *) {
  int16_t buf[256];
  uint32_t heard = 0;
  for (;;) {
    if (!mic_ok) heard = millis();
    else {
      int got;
      while ((got = halo_mic_read(buf, 256)) > 0) {
        xSemaphoreTake(au_mx, portMAX_DELAY);
#ifdef RAVE_BENCH
        const uint32_t blen = bench_len();
        for (int i = 0; i < got; i++) {
          buf[i] = bench_pcm[bench_pos];
          if (++bench_pos >= blen) bench_pos = 0;
        }
#endif
        audio_push(buf, got, millis());
        xSemaphoreGive(au_mx);
        heard = millis();
      }
      if (millis() - heard > 1000) {  // (they went quiet: off, and on again in 2 s)
        halo_logf("rave: no samples from the microphones for a second: starting them again\n");
        halo_mic_end();
        mic_at = millis() + 2000, mic_ok = false;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(8));
  }
}
// The CPU's clock, changed between a frame's parts (update): PLL to PLL, so the buses, I2S and USB keep theirs. ESP-IDF's
// own switch (soc/rtc.h), not a public call: look again when the core is updated
static rtc_cpu_freq_config_t cpu_cfg_80, cpu_cfg_160, cpu_cfg_240;
static int cpu_cur_mhz = 240;
static inline void cpu_set_mhz(int mhz) {
  if (mhz == cpu_cur_mhz) return;
  rtc_clk_cpu_freq_set_config_fast(mhz == 80 ? &cpu_cfg_80 : mhz == 160 ? &cpu_cfg_160 : &cpu_cfg_240);
  cpu_cur_mhz = mhz;
}

static volatile int cmd_scene = -1, cmd_bg = -1;
static volatile bool cmd_auto;
static uint32_t pf_n;
static uint64_t pf_audio, pf_step, pf_render, pf_top, pf_wait;  // microseconds (the CPU's cycles change their length)
static volatile bool cmd_perf;
static void perf() {
  const float n = pf_n ? 1000.0f * pf_n : 1;
  halo_logf("rave: %s: audio %.2f ms, step %.2f, render (both cores) %.2f (top half %.2f, then waiting for the bottom %.2f), over %lu frames\n",
            SCENES[show_scene].name, pf_audio / n, pf_step / n, pf_render / n, pf_top / n, pf_wait / n, (unsigned long)pf_n);
  pf_n = 0, pf_audio = pf_step = pf_render = pf_top = pf_wait = 0;
}

// "bench": each building block alone over every LED, on this core, between frames — cycles per LED
static volatile bool cmd_bench;
static void bench() {
  int n = 0;
  for (int j = 0; j < LG; j++) n += row_i1[j] - row_i0[j] + 1;
  volatile float sink = 0;
  uint32_t c;
  auto each = [&](auto f) {
    c = esp_cpu_get_cycle_count();
    for (int j = 0; j < LG; j++)
      for (int i = row_i0[j]; i <= row_i1[j]; i++) f(j * LG + i, i, j);
    return (esp_cpu_get_cycle_count() - c) / (float)n;
  };
  const float loop = each([&](int k, int, int) { sink += k; });
  c = esp_cpu_get_cycle_count();
  bg_fill(0, LG - 1);
  const float bg = (esp_cpu_get_cycle_count() - c) / (float)n;
  const float wp = each([&](int k, int i, int j) { float a, b; warp_uv(k, j, i + 0.5f - LMID, j + 0.5f - LMID, a, b); sink += a; });
  c = esp_cpu_get_cycle_count();
  compose_rows(0, LG - 1);
  const float co = (esp_cpu_get_cycle_count() - c) / (float)n;
  const int saved_cut = show_cut;
  show_cut = -1;
  c = esp_cpu_get_cycle_count();
  SCENES[show_scene].render(svb, shb, 0, LG - 1);
  const float sc = (esp_cpu_get_cycle_count() - c) / (float)n;
  show_cut = saved_cut;
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_CROSS  // (the cross's keyframes: only in a build that has the cross)
  const int saved_kf = kf_pool_used;
  kf_pool_reset();
  const KfPair p = kf_pair(KF_CROSS, 7.3f);
  const float kf = each([&](int k, int i, int j) { int v, t; kf_at(p, i + 0.5f, j + 0.5f, v, t); sink += v; });
  const float mo = each([&](int k, int i, int j) { int v, t, a, b, g; motif_at(p, 0.9f, k, j, i + 0.5f - LMID, j + 0.5f - LMID, v, t, a, b, g); sink += v; });
  kf_pool_used = saved_kf;
#else
  const float kf = 0, mo = 0;
#endif
  xSemaphoreTake(au_mx, portMAX_DELAY);
  c = esp_cpu_get_cycle_count();
  analyze(millis());
  const float an = (esp_cpu_get_cycle_count() - c) / 240000.0f;
  xSemaphoreGive(au_mx);
  halo_logf("bench (cycles/LED, %d LEDs): loop %.0f, bg_at(%s) %.0f, warp_uv %.0f, kf_at %.0f, motif_at %.0f, compose %.0f, %s render %.0f; analyze %.2f ms (%s FFT)\n",
            n, loop, BG_NAMES[BG.mode], bg, wp, kf, mo, co, SCENES[show_scene].name, sc, an, au_dsp ? "esp-dsp" : "plain");
}

static void update(float dt) {
  cpu_set_mhz(240);
  if (cmd_bench) cmd_bench = false, bench();
  if (cmd_perf) cmd_perf = false, perf();
#ifdef RAVE_BENCH
  if (cmd_benchgo >= 0) {
    const int tgt = cmd_benchgo;
    cmd_benchgo = -1;
    const uint32_t now = millis();
    xSemaphoreTake(au_mx, portMAX_DELAY);
    bench_pos = 0;
    memset(au_hist, 0, sizeof au_hist);
    au_at = au_fresh = au_runs = 0;
    memset(au_tgt, 0, sizeof au_tgt);
    memset(au_prev, 0, sizeof au_prev);
    au_tgt_new = false;
    au_top = TOP_MIN;
    fl_mean = fl_var = 0;
    last_beat_ms = 0;
    au_beat = au_drop = false;
    au_str = 0;
    au_bpm = 0;
    au_loud_s = au_loud_l = -90;
    au_warm = false;
    au_warm_ms = now;
    au_drop_ms = now - 10000;
    au_heard_ms = now;
    memset(ioi, 0, sizeof ioi);
    memset(bt, 0, sizeof bt);
    bt_n = 0;
    memset(&A, 0, sizeof A);
    A.loud_s = A.loud_l = -90;
    xSemaphoreGive(au_mx);
    rng_s = 0x12345678;
    memset(&BG, 0, sizeof BG);
    bg_has_spk = false;
    memset(&W, 0, sizeof W);
    ghue = 0;
    flash = 0;
    show_to = -1;
    show_want = -1;
    show_trans = 0;
    show_age = 0;
    show_beats = 0;
    if (tgt >= SCENE_N) {
      show_scene = 0;
      show_auto = true;
    } else {
      show_scene = tgt;
      show_auto = false;
    }
    SCENES[show_scene].enter();
    show_entered = true;
    pf_n = 0, pf_audio = pf_step = pf_render = pf_top = pf_wait = 0;
    halo_logf("benchgo: %s started\n", tgt >= SCENE_N ? "show" : SCENES[show_scene].name);
  }
#endif
  const int64_t t0 = esp_timer_get_time();
  halo_finger_update();
  if (halo_finger.tap || halo_boot_click()) show_next();
  if (cmd_scene >= 0) show_go(cmd_scene), cmd_scene = -1;
  if (cmd_bg >= 0) bg_mode(cmd_bg), cmd_bg = -1;
  if (cmd_auto) show_auto = !show_auto, cmd_auto = false;

  if (!mic_ok && (int32_t)(millis() - mic_at) >= 0) {
    mic_at = millis() + 2000;
    const int r = halo_mic_begin(22050);
    if (r > 0) {
      audio_codecs_trim();
      xSemaphoreTake(au_mx, portMAX_DELAY);
      audio_init(r);
      xSemaphoreGive(au_mx);
      mic_ok = true;
    }
  }
  audio_frame(dt, millis());
  const int64_t t1 = esp_timer_get_time();
  show_step_bg(dt);
  const bool need_bg = show_need_bg();
  w_do_bg = need_bg;
  xSemaphoreGive(w_bg_go);
  show_step_scenes(dt);
  const int64_t t2 = esp_timer_get_time();
  xSemaphoreGive(w_rnd_go);
  if (need_bg) xSemaphoreTake(w_bg_top, portMAX_DELAY);
  show_render(0, LG / 2 - 1, false);
  compose_rows(0, LG / 2 - 1);
  const int64_t t3 = esp_timer_get_time();
  xSemaphoreTake(w_done, portMAX_DELAY);
  const int64_t t4 = esp_timer_get_time();
  pf_top += t3 - t2, pf_wait += t4 - t3;
  halo_heavy();  // (every frame goes out behind the panel's scan: no switching between the two ways)
  halo_damage_all();
  pf_audio += t1 - t0, pf_step += t2 - t1, pf_render += t4 - t2, pf_n++;
  // Drawing the bands and sending them (~10 ms) needs little: 80 MHz, unless this frame took long to make (33 mW)
  const int64_t upd_us = t4 - t0;
  cpu_set_mhz(upd_us < 5600 ? 80 : upd_us < 6600 ? 160 : 240);
}

void setup() {
  rtc_clk_cpu_freq_mhz_to_config(80, &cpu_cfg_80);
  rtc_clk_cpu_freq_mhz_to_config(160, &cpu_cfg_160);
  rtc_clk_cpu_freq_mhz_to_config(240, &cpu_cfg_240);
  rave_init();
  compose_init();
  // Pre-build constant scene tables and keyframe bboxes once at boot so first entry/dissolve never spikes update()
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_CROSS
  kf_precache(KF_CROSS);
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_DNA
  kf_precache(KF_DNA), kf_precache(KF_DNA_S0), kf_precache(KF_DNA_S1);
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_CADUCEUS
  kf_precache(KF_CAD);
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_HEART
  heart_init_tables();
  kf_precache(KF_HEART);
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_MOLECULES
  molecules_init_tables();
  kf_precache(MOLECULES_KF_SERO), kf_precache(MOLECULES_KF_DOPA);
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_KALEIDO
  kaleido_init_tables();
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_XRAY
  xray_init_tables();
#endif
  audio_init(22050);
  rave_logf = halo_logf;
  OFF_C[0] = 0, OFF_C[1] = halo_565(0x0A0A0A), OFF_C[2] = halo_565(0x161616);
  w_bg_go = xSemaphoreCreateBinary(), w_bg_top = xSemaphoreCreateBinary();
  w_rnd_go = xSemaphoreCreateBinary(), w_done = xSemaphoreCreateBinary();
  au_mx = xSemaphoreCreateMutex(), au_snap_mx = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(render_worker, "rave_render", 4096, nullptr, 6, nullptr, 0);
  HaloConfig cfg;
  cfg.name = "rave";
  cfg.brightness = 220;
  cfg.two_cores = false;  // (draw is quick enough for one: the other sleeps through it, 12 mW)
  halo_begin(update, draw, cfg);
  halo_command("scene", [](const char *a) {
    const int s = show_find(a);
    if (s < 0 && !isdigit((uint8_t)*a)) return halo_logf("rave: no scene \"%s\"\n", a);
    cmd_scene = s >= 0 ? s : constrain(atoi(a), 0, SCENE_N - 1);
  });
  halo_command("auto", [](const char *) { cmd_auto = true; });
  halo_command("bench", [](const char *) { cmd_bench = true; });
  halo_command("bg", [](const char *a) { cmd_bg = constrain(atoi(a), 0, BG_N - 1); });
  halo_command("beats", [](const char *) { log_beats = !log_beats; });
  halo_command("dbg", [](const char *) {
    float m1 = -90, m2 = -90;
    halo_mic_db2(m1, m2);
    halo_logf("rave: scene %s (%.1f s, %d beats)%s, bg %s, E %.2f bass %.2f mid %.2f treble %.2f, bpm %.0f, loud %.1f/%.1f, mic %s (%.1f/%.1f dB)\n",
              SCENES[show_scene].name, show_age, show_beats, show_auto ? "" : " [held]", BG_NAMES[BG.mode], A.E, A.BASS,
              A.MID, A.TREB, A.bpm, A.loud_s, A.loud_l, mic_ok ? "on" : "OFF", m1, m2);
  });
  halo_command("perf", [](const char *) { cmd_perf = true; });
#ifdef RAVE_BENCH
  halo_command("benchgo", [](const char *a) {
    if (!strcmp(a, "show")) { cmd_benchgo = SCENE_N; return; }
    const int s = show_find(a);
    if (s < 0 && !isdigit((uint8_t)*a)) return halo_logf("benchgo: no scene \"%s\"\n", a);
    cmd_benchgo = s >= 0 ? s : constrain(atoi(a), 0, SCENE_N - 1);
  });
#endif
  xTaskCreatePinnedToCore(audio_task, "rave_audio", 4096, nullptr, 3, nullptr, 0);
  halo_logf("rave: %d scenes\n", SCENE_N);
}

void loop() {
  halo_loop();
}
