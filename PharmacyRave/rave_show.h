// rave_show.h — the show: which scene is on, the dissolve into the next one, the cycling hue and the white flash. After
// scenes.h (SCENES, SCENE_N). show_step once a frame, then show_render over all rows (the board: two halves at once).
#pragma once
#include "rave.h"

static uint8_t val[LN], hue[LN];  // what the LEDs show: brightness, hue (before the cycling hue)
static uint8_t svb[LN], shb[LN];  // the scene coming during a dissolve
static int show_scene, show_to = -1, show_beats;
static float show_trans, show_age;  // (ghue, flash: rave.h, so the scenes can read them)
static bool show_auto = true, show_entered;
static int show_want = -1;  // asked for during a dissolve: the next one after it

// Start the dissolve into scene s (half a second; LEDs switch over in a random order)
static void show_go(int s) {
  if (s < 0 || s >= SCENE_N) return;
  if (show_to >= 0) {
    show_want = s;
    return;
  }
  if (s == show_scene) return;
  show_to = s, show_trans = 0;
  BG.locked = false;
  SCENES[s].enter();
  ghue += 70;
}
static void show_next() {  // the one after what is on, or coming
  show_go(((show_want >= 0 ? show_want : show_to >= 0 ? show_to : show_scene) + 1) % SCENE_N);
}
static inline bool show_need_bg() { return show_to >= 0 || !SCENES[show_scene].no_bg; }
static void show_step_bg(float dt) {
  if (show_to >= 0 && show_trans >= 1) {
    show_scene = show_to, show_to = -1, show_age = 0, show_beats = 0;
    const int s = show_want;
    show_want = -1, show_go(s);
  }
  flash *= expf(-dt / 0.07f);
  if (A.beat) {
    ghue += 10 * A.beat_str, show_beats++;
    if (A.beat_str > 0.7f) flash = rmax(flash, 0.35f * (A.beat_str - 0.6f) / 0.4f);
  }
  if (A.drop) ghue += 128, flash = rmax(flash, 0.6f);
  ghue += dt * (5 + 28 * A.E);
  while (ghue >= 256) ghue -= 256;
  show_age += dt;
  // Next scene: 16 beats (8 s at least) or 30 s. Not on a drop: a scene's build-up (a countdown, a defib's charge, pills
  // gathering) pays off in that scene's own drop
  if (show_auto && show_to < 0 && ((show_beats >= 16 && show_age > 8) || show_age > 30))
    show_next();
  if (!show_entered) SCENES[show_scene].enter(), show_entered = true;
  bg_step(dt);
}
static void show_step_scenes(float dt) {
  warp_step(dt);
  kf_pool_reset();
  SCENES[show_scene].step(dt);
  if (show_to >= 0) SCENES[show_to].step(dt), show_trans += dt / 0.5f;
  show_a_val = val;
  show_cut = show_to >= 0 ? (show_trans <= 0 ? 0 : show_trans >= 1 ? 256 : (int)(show_trans * 256)) : -1;
}
static void show_step(float dt) {
  show_step_bg(dt);
  show_step_scenes(dt);
}
static void show_render(int j0, int j1, bool do_bg = true) {
  if (do_bg && show_need_bg()) bg_fill(j0, j1);
  SCENES[show_scene].render(val, hue, j0, j1);
  if (show_to >= 0) {
    SCENES[show_to].render(svb, shb, j0, j1);
    const int k0 = j0 * LG, k1 = (j1 + 1) * LG, cut = show_cut;
    for (int k = k0; k < k1; k++)
      if (L_n[k] < cut) val[k] = svb[k], hue[k] = shb[k];
  }
}
static int show_find(const char *name) {
  for (int s = 0; s < SCENE_N; s++)
    if (!strcmp(SCENES[s].name, name)) return s;
  return -1;
}
