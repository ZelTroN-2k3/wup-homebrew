#pragma once
/* ═══════════════════════════════════════════════════════════════════════════
   s_builder.h — the Builder clock face (face 11) and Buddy, the same worker living on every page.

   Builder: the digits are made of loose bars, all the same length, so any bar fits any slot. A little stick
   worker rebuilds the time every minute: he pulls out the bars that have to go, carries them to where a bar
   is needed, fetches spares from the crate and throws leftovers back in. Between minutes he wanders, sits on
   a digit, leans, stretches, polishes a bar; at night he sleeps on the ground. Above the digits: the real sun
   or moon on its arc, and the real weather, which lands on the bars (rain splashes, snow piles up). In the
   rain he idles under an umbrella. On the hour he launches fireworks from the crate. A tap makes him wave.

   Buddy (Settings > Buddy): the worker at half size stands on the status bar of every page, on the dot of
   the page you are on, and hops to the new dot when you change page. He jogs while the stopwatch runs,
   checks his watch while a timer runs, holds an umbrella when it rains, sleeps at night, waves on a tap.

   Drawing goes straight into the frame buffer in integer maths (bdCap): TFT_eSPI's drawWideLine costs
   0.8-2.7 ms per call on the C3, measured with the console "bench" command.
   Prototype of the face logic: prototypes/builder_face.html. Everything is static (~4 KB).
   ═══════════════════════════════════════════════════════════════════════════ */

/* <functional> replaced with plain callback pointer for libwup */
#define BD_GY   92                   // ground line (content y): the scene sits a little high, the date strip below gets room
#define BD_DW   25                   // digit box
#define BD_DH   45
#define BD_TOP  (BD_GY - BD_DH)
#define BD_BL   6.f                  // half bar length (between the round ends)
#define BD_BW   5.f                  // bar thickness
const int BD_DX[4] = {4, 34, 73, 103};
const int BD_COLX = 66, BD_CX0 = 134, BD_CX1 = 156, BD_CTOP = BD_GY - 13, BD_CCX = 145, BD_FETCH = 129;
const float BD_G = 720;
const uint8_t BD_MASK[11] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F, 0x40};   // bit0 a .. bit6 g; 10 = dash
extern volatile uint8_t pw;                 // power state (s_actions.h): 0 on, 1 dimmed

struct BdPt { float x, y; };
struct BdBar { float x, y, ang; };
static BdBar bdSlot(int d, int s) {
  float x0 = BD_DX[d], cx = x0 + BD_DW / 2.f, L = x0 + 2.5f, R = x0 + BD_DW - 2.5f; const float V = PI / 2;
  switch (s) {
    case 0: return {cx, BD_TOP + 2.5f, 0};   case 1: return {R, BD_TOP + 12.5f, V};
    case 2: return {R, BD_TOP + 32.5f, V};   case 3: return {cx, BD_TOP + 42.5f, 0};
    case 4: return {L, BD_TOP + 32.5f, V};   case 5: return {L, BD_TOP + 12.5f, V};
    default: return {cx, BD_TOP + 22.5f, 0};
  }
}
static float frnd(float a, float b) { return a + (b - a) * (float)random(10001) / 10000.f; }
static float bdCl(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

// ── fast anti-aliased drawing straight into the frame buffer ───────────────
// Coordinates are local; bdOX/bdOY move them to the screen, the clip rect is in screen pixels.
int bdOX = 0, bdOY = SB, bdCX0 = 0, bdCX1 = W, bdCY0 = SB, bdCY1 = H;
static void bdSpace(bool face) {             // face: content coords on the sliding page; else whole screen
  fbP = (uint16_t*)spr.getPointer();
  if (face) { bdOX = curDX; bdOY = SB; bdCX0 = max(0, curDX); bdCX1 = min(W, curDX + W); bdCY0 = SB; bdCY1 = H; }
  else { bdOX = 0; bdOY = 0; bdCX0 = 0; bdCX1 = W; bdCY0 = 0; bdCY1 = SB; }
}
static inline void bdPx(int x, int y, uint16_t c, uint8_t a) {
  int ax = x + bdOX, ay = y + bdOY;
  if (a < 8 || ax < bdCX0 || ax >= bdCX1 || ay < bdCY0 || ay >= bdCY1) return;
  uint16_t* p = fbP + ay * W + ax;
  uint16_t v = a >= 248 ? c : blend565(c, (uint16_t)((*p >> 8) | (*p << 8)), a);
  *p = (uint16_t)((v >> 8) | (v << 8));
}
// round-capped line, distances in 1/16 px, no floats per pixel
static void bdCap(float fax, float fay, float fbx, float fby, float wd, uint16_t col, uint8_t al = 255) {
  int ax = (int)(fax * 16), ay = (int)(fay * 16), bx = (int)(fbx * 16), by = (int)(fby * 16), r = (int)(wd * 8);
  int ro = r + 8, ri = max(0, r - 8), ro2 = ro * ro, ri2 = ri * ri, span = max(1, ro2 - ri2);
  int x0 = max((min(ax, bx) - ro) >> 4, bdCX0 - bdOX), x1 = min((max(ax, bx) + ro) >> 4, bdCX1 - bdOX - 1);
  int y0 = max((min(ay, by) - ro) >> 4, bdCY0 - bdOY), y1 = min((max(ay, by) + ro) >> 4, bdCY1 - bdOY - 1);
  int dx = bx - ax, dy = by - ay, L2 = dx * dx + dy * dy;
  for (int py = y0; py <= y1; py++) {
    int qy = py * 16 + 8 - ay;
    for (int px = x0; px <= x1; px++) {
      int qx = px * 16 + 8 - ax, t = qx * dx + qy * dy, ex = qx, ey = qy;
      if (L2 && t > 0) { if (t >= L2) { ex = qx - dx; ey = qy - dy; } else { ex = qx - dx * t / L2; ey = qy - dy * t / L2; } }
      int d2 = ex * ex + ey * ey;
      if (d2 < ro2) bdPx(px, py, col, (uint8_t)(((d2 <= ri2 ? 255 : (ro2 - d2) * 255 / span) * al) >> 8));
    }
  }
}
static inline void bdDot(float x, float y, float r, uint16_t col, uint8_t al = 255) { bdCap(x, y, x, y, r * 2, col, al); }
// The face's background: the live sky (light by day, navy at night) when it is on, else the theme. Everything that blends
// with the background (outlines, ghost slots, particles) asks bdBg, so it looks right on either.
bool bdSkyOn = false, bdSkyEnable = true;    // live day/dusk/night sky on Wii U GamePad (toggleable with ZL / sidebar)
uint16_t bdSkyT = 0, bdSkyH = 0, bdGround = 0;
static uint16_t bdBg(int y) {
  if (!bdSkyOn) return bgv(y);
  if (y >= BD_GY) return bdGround;
  return mixc(bdSkyH, bdSkyT, (uint8_t)constrain(y * 255 / BD_GY, 0, 255));
}

// ── world state ─────────────────────────────────────────────────────────────
uint8_t bdSlots[28]; int8_t bdTgt[4], bdNxt[4]; uint32_t bdSeenMs = 0; float bdClock = 0, bdCrateKick = 0, bdFlash = 0;
int bdMin = 0, bdHour = 0, bdFireHour = -1; uint8_t bdWxMode = 0;   // bdWxMode: console override, 0 = real weather
struct BdFly { float x, y, ang, vx, vy, va, t, T; bool on; } bdFly[4];
struct BdPart { float x, y, vx, vy, t, life, g; uint8_t k; uint16_t col; } bdP[96];   // k: 0 off, 1 spark, 2 dust, 3 Z, 4 splash
struct BdDrop { float x, y, vy, ph; bool on; } bdDrops[48];
struct BdRocket { float x, y, vx, vy; bool on; uint16_t col; } bdRk[3];
int16_t bdSurf[W]; float bdSnowD[W]; int16_t bdSnowY[W];

enum : uint8_t { L_AUTO, L_STAND, L_WALK, L_AIR, L_FRONT, L_CROSS, L_TAP, L_SIT, L_LIE };
struct BdMan { float x, h, vy, vx, surf, ph, crouch, lean, hdx, hdy, blink, land, emoteT, gy, sc; bool air, moving, run, working, carry, front, kick, umb;
  int8_t face; uint8_t legs, workN, eyes; char emote; float shiver; BdPt hand[2]; BdBar bar;
  uint8_t id; bool hat, world, active; uint16_t scarf; };          // world: lives in the Builder scene (dust, birds); scarf 0 = none
struct BdPose { float crouch, lean, hdx, hdy, shiver; BdPt hand[2]; bool hs[2]; uint8_t legs, eyes; bool front, kick, barSet, umb; BdBar bar; };   // eyes: 0, 1 closed, 2 happy, 3 wide
enum : uint8_t { E_NONE, E_CLOSED, E_HAPPY, E_WIDE };
BdMan bdBuddy; BdPose bdBuddyP;
BdMan* bdM = &bdBuddy; BdPose* bdMP = &bdBuddyP;              // the man the shared code below works on
#define bm (*bdM)
#define bp (*bdMP)

// ── worker actions ──────────────────────────────────────────────────────────
enum : uint8_t { A_WALK = 1, A_REACH, A_THROW, A_FETCH, A_WAIT, A_WATCH, A_WAVE, A_YAY, A_STRETCH, A_LOOK, A_LEAN, A_POLISH, A_SIT, A_HOP, A_SLEEP, A_GETUP, A_STARTLE, A_FIRE, A_UMB,
                 A_KITE, A_PLANE };
enum : uint8_t { F_IDLE = 1, F_PRE = 2, F_TAP = 4 };
struct BdAct { uint8_t type, ph, d, s, flags; bool grab; float t, x, dur, wave, zt; };
// The worker (hard hat, orange scarf). One worker on purpose: the screen is small. The action code below works on him
// through these macros, so the same code could drive more workers later (bdUseC picks one).
struct BdCrew { BdMan m; BdPose p; BdAct q[8]; int qn; BdAct cur; bool hasCur; };
BdCrew crew[1]; BdCrew* bdC = &crew[0];
#define bq (bdC->q)
#define bqn (bdC->qn)
#define ba (bdC->cur)
#define baOn (bdC->hasCur)
static void bdUseC(int i) { bdC = &crew[i]; bdM = &crew[i].m; bdMP = &crew[i].p; }
static void bdUse(bool buddy) { if (buddy) { bdM = &bdBuddy; bdMP = &bdBuddyP; } else bdUseC(0); }
int8_t bdClaims[28];                         // which crew member is going for each slot (-1 nobody)
static void bdRelease() { for (auto& c : bdClaims) if (c == (int8_t)bm.id) c = -1; }
static BdAct bdMk(uint8_t type, uint8_t fl = 0, float dur = 0) { BdAct a; memset(&a, 0, sizeof a); a.type = type; a.flags = fl; a.dur = dur; return a; }
static void bdPush(const BdAct& a) { if (bqn < 8) bq[bqn++] = a; }
static void bdWalk(float x, uint8_t fl = 0) { BdAct a = bdMk(A_WALK, fl); a.x = bdCl(x, 3, 130); bdPush(a); }
static void bdReach(int d, int s, bool grab) { BdAct a = bdMk(A_REACH); a.d = d; a.s = s; a.grab = grab; bdPush(a); }
static void bdClear() { bqn = 0; baOn = false; }
void bdKiteLose();
static void bdInterrupt() {                 // stop an idle action, leaving gracefully
  uint8_t ty = baOn ? ba.type : 0; bdClear();
  if (ty == A_KITE) bdKiteLose();
  if (ty == A_SIT) bdPush(bdMk(A_HOP)); else if (ty == A_SLEEP) bdPush(bdMk(A_GETUP));
}

// ── helpers ─────────────────────────────────────────────────────────────────
static void bdDigits(int h, int m, int8_t* o) {
  if (!R.timeSynced) { for (int i = 0; i < 4; i++) o[i] = 10; return; }
  if (S.h24) { o[0] = h / 10; o[1] = h % 10; } else { int hh = h % 12; if (!hh) hh = 12; o[0] = hh >= 10 ? 1 : -1; o[1] = hh % 10; }
  o[2] = m / 10; o[3] = m % 10;
}
static uint8_t bdMaskOf(int8_t d) { return d < 0 ? 0 : BD_MASK[d]; }
static int bdScan(const int8_t* dg, bool rem, int* bd = nullptr, int* bs = nullptr) {   // bars to take out / put in; nearest one to the worker
  int n = 0; float best = 1e9; if (bd) *bd = -1;
  for (int d = 0; d < 4; d++) { uint8_t m = bdMaskOf(dg[d]);
    for (int s = 0; s < 7; s++) { bool on = (m >> s) & 1, pl = bdSlots[d * 7 + s];
      if (rem ? (pl && !on) : (!pl && on)) { n++; int8_t c = bdClaims[d * 7 + s]; if (c >= 0 && c != (int8_t)bm.id) continue;
        float dx = fabsf(bdSlot(d, s).x - bm.x); if (dx < best && bd) { best = dx; *bd = d; *bs = s; } } } }
  return n;
}
static int bdDiffN(const int8_t* dg) { return bdScan(dg, true) + bdScan(dg, false); }
static void bdSnap() { for (int d = 0; d < 4; d++) for (int s = 0; s < 7; s++) bdSlots[d * 7 + s] = (bdMaskOf(bdTgt[d]) >> s) & 1; }
static void bdEmote(char c, float t) { bm.emote = c; bm.emoteT = t; }
static void bdPart(uint8_t k, float x, float y, float vx, float vy, float life, uint16_t col, float g = 80) {
  for (auto& p : bdP) if (!p.k) { p = {x, y, vx, vy, 0, life, g, k, col}; return; }
}
static void bdSparks(float x, float y, int n, uint16_t col) { for (int i = 0; i < n; i++) { float a = frnd(0, 2 * PI), v = frnd(20, 55); bdPart(1, x, y, cosf(a) * v, sinf(a) * v - 15, frnd(.25f, .5f), col); } }
static void bdDust(float x, float y, int n) { for (int i = 0; i < n; i++) bdPart(2, x + frnd(-3, 3), y, frnd(-14, 14), frnd(-10, -2), frnd(.3f, .55f), 0, 0); }
static void bdJump(float apex) { bm.vy = sqrtf(2 * BD_G * max(2.f, apex)); bm.air = true; }
struct BdFr { float fy, hx, hy, dx, dy; BdPt sh, neck, head; };
static BdFr bdFrame() {                       // hip / shoulder / head from the smoothed pose (scaled)
  BdFr f; float s = bm.sc; f.fy = bm.gy - bm.h;
  f.hx = bm.x + (bm.shiver > 0 ? (float)((int)random(3) - 1) * .4f * bm.shiver : 0);
  f.hy = bm.legs == L_SIT ? f.fy - 1.2f * s : f.fy - (11 - 6 * bm.crouch) * s;
  float sd = bm.front ? 1 : bm.face; f.dx = sinf(bm.lean) * sd * s; f.dy = -cosf(bm.lean) * s;
  f.sh = {f.hx + f.dx * 7, f.hy + f.dy * 7}; f.neck = {f.hx + f.dx * 8.2f, f.hy + f.dy * 8.2f};
  f.head = {f.hx + f.dx * 12 + bm.hdx * s, f.hy + f.dy * 12 + bm.hdy * s};
  return f;
}
static void bdGrips(const BdBar& b, BdPt* o) { float ux = cosf(b.ang), uy = sinf(b.ang);
  o[0] = {b.x - ux * 2.4f, b.y - uy * 2.4f + 1.2f}; o[1] = {b.x + ux * 2.4f, b.y + uy * 2.4f + 1.2f}; }
static BdBar bdChest() { return {bm.x + bm.face * 4.5f, bm.gy - bm.h - 16.5f - (bm.moving ? fabsf(sinf(bm.ph)) * .7f : 0), 0}; }
static void bdHand(int i, float x, float y) { bp.hs[i] = true; bp.hand[i] = {x, y}; }
static void bdBarTo(float x, float y, float a) { bp.barSet = true; bp.bar = {x, y, a}; }
static void bdWaveArm(float t) { BdFr fr = bdFrame(); float s = bm.sc; bp.eyes = 2; bdHand(1, fr.sh.x + (6.5f + sinf(t * 14) * 1.6f) * s, fr.sh.y - 5.5f * s); }
static void bdWatchArms() { BdFr fr = bdFrame(); float s = bm.sc;
  bdHand(0, fr.sh.x + bm.face * 4.2f * s, fr.sh.y + 2.6f * s); bdHand(1, fr.sh.x + bm.face * 3.2f * s, fr.sh.y + 2.2f * s); bp.hdx = bm.face * .5f; bp.hdy = .8f; }
static int bdWeather() {                     // 0 clear, 1 drizzle, 2 rain, 3 storm, 4 snow
  if (bdWxMode) return bdWxMode - 1;
  Wx w = wxCopy(); if (!w.valid) return 0;
  switch (wxIcon(w.code)) { case WI_DRIZZLE: return 1; case WI_RAIN: return 2; case WI_STORM: return 3; case WI_SNOW: return 4; default: return 0; }
}

// ── sky life (ported from Halo's Crew face at half scale): clouds, stars, birds, a kite, a paper plane ──
struct BdCloud { float x, y, s, v; } bdClouds[3]; int bdNCloud = 0, bdCloudKind = -1;
struct BdStar { uint8_t x, y, p; } bdStars[26];
struct BdKite { bool on, lost, reel; uint8_t owner; float x, y, vx, vy, t; } bdKite = {};
struct BdPlane { bool on; int8_t f; float x, y, y0, t, a; } bdPlane = {};
enum : uint8_t { B_AWAY = 0, B_FLY, B_PERCH, B_FLEE };
enum : uint8_t { PK_DIGIT = 0, PK_CRATE, PK_HAT };
struct BdBird { uint8_t st, pk; int8_t pd, face; float x, y, tx, ty, t, wait, flap, hop, peck, px; } bdBirds[2];
static void bdConfetti() {
  const uint16_t cs[5] = {C565(255, 198, 30), C565(91, 140, 255), C565(255, 90, 120), C565(59, 224, 192), COL_WHITE};
  for (int i = 0; i < 34; i++) bdPart(5, frnd(0, W), frnd(-24, -1), frnd(0, 6.28f), frnd(18, 34), 4, cs[i % 5], 0);
}

// ── one step of the worker's current action; true = finished ────────────────
static bool bdStep(BdAct& a, float dt, bool sleepy) {
  float fy = BD_GY - bm.h;
  switch (a.type) {
    case A_WALK: {
      if (bm.air) return false;
      if (bm.surf > 0) { bm.surf = 0; bm.air = true; bm.vy = 40; return false; }   // never walk along the top of a digit
      float dx = a.x - bm.x; if (fabsf(dx) < .5f) { bm.x = a.x; return true; }
      float sp = bm.run ? 64 : sleepy ? 22 : 34;
      bm.face = dx > 0 ? 1 : -1; float st = min(fabsf(dx), sp * dt);
      bm.x += st * bm.face; bm.ph = fmodf(bm.ph + st * 2 * PI / 12.8f, 2 * PI); bm.moving = true; bp.lean = bm.run ? .22f : .07f;
      return false;
    }
    case A_REACH: {                          // grab a bar out of a slot, or put the carried bar into one
      BdBar sp = bdSlot(a.d, a.s); float hn = (BD_GY - sp.y) - 1.2f; bool jump = hn > 26.5f, place = !a.grab;
      float cr = bdCl((9.5f - hn) / 6, 0, 1), ln = hn < 5 ? .45f : 0; int k = a.d * 7 + a.s;
      auto swap = [&](bool dustIt) {
        if (place && bm.carry) { bm.carry = false; bdSlots[k] = 1; bdSparks(sp.x, sp.y, 7, T->pri); sa_play(SA_BAR_PLACE); }
        else if (!place && bdSlots[k]) { bdSlots[k] = 0; bm.carry = true; bm.bar = sp; if (dustIt) bdDust(sp.x, sp.y, 3); sa_play(SA_BAR_GRAB); }
        a.ph = 2; a.t = 0;
      };
      if (a.ph == 0) {                       // get ready: turn the bar the right way, crouch for a jump
        if (bm.carry) { if (jump) bdBarTo(sp.x, fy - 25, sp.ang); else { BdBar c = bdChest(); bdBarTo(c.x, c.y, sp.ang); } }
        else if (jump) { bdHand(0, bm.x - 3, fy - 22); bdHand(1, bm.x + 3, fy - 22); }
        bp.crouch = jump ? .5f : cr * .5f;
        if (a.t > (jump ? .16f : .1f)) { a.ph = 1; a.t = 0; if (jump) { bdJump(hn - 26.5f); sa_play(SA_JUMP); } }
        return false;
      }
      if (a.ph == 1) {
        if (jump) {
          if (place && bm.carry) bdBarTo(sp.x, max(sp.y, fy - 28.2f), sp.ang);
          else if (!bm.carry) { BdPt g[2]; bdGrips(sp, g); bdHand(0, g[0].x, g[0].y); bdHand(1, g[1].x, g[1].y); }
          if (bm.vy <= 0) swap(true);        // top of the jump
        } else {
          bp.crouch = cr; bp.lean = ln;
          if (place && bm.carry) bdBarTo(sp.x, sp.y, sp.ang);
          else if (!bm.carry) { BdPt g[2]; bdGrips(sp, g); bdHand(0, g[0].x, g[0].y); bdHand(1, g[1].x, g[1].y); }
          if (a.t > .3f) swap(false);
        }
        return false;
      }
      if (!bm.carry && place && bm.air) { bdHand(0, bm.x - 3.5f, fy - 26); bdHand(1, bm.x + 3.5f, fy - 26); }
      if (bm.air) { a.t = 0; return false; }
      bp.crouch = bm.carry ? 0 : max(0.f, cr * (1 - a.t * 4));
      return a.t > .22f;
    }
    case A_THROW: {                          // lob the bar into the crate
      if (a.ph == 0) {
        bm.face = BD_CCX > bm.x ? 1 : -1;
        bdBarTo(bm.x - bm.face * 4, fy - 25, -bm.face * .5f); bp.lean = -.15f;
        if (!bm.carry) return a.t > .3f;
        if (a.t > .24f) {
          float tx = BD_CCX + frnd(-3, 3), ty = BD_CTOP + 5, dx = tx - bm.bar.x, dy = ty - bm.bar.y, Tf = .42f + fabsf(dx) / 230;
          for (auto& f : bdFly) if (!f.on) { f = {bm.bar.x, bm.bar.y, bm.bar.ang, dx / Tf, (dy - .5f * BD_G * Tf * Tf) / Tf, bm.face * frnd(9, 14), 0, Tf, true}; break; }
          sa_play(SA_THROW);
          bm.carry = false; a.ph = 1; a.t = 0;
        }
        return false;
      }
      BdFr fr = bdFrame(); bdHand(0, fr.sh.x + bm.face * 6, fr.sh.y - 5); bdHand(1, fr.sh.x + bm.face * 7, fr.sh.y - 3); bp.lean = .18f;
      return a.t > .32f;
    }
    case A_FETCH: {                          // reach into the crate for a spare
      bm.face = 1;
      if (a.ph == 0) {
        bp.crouch = .6f; bp.lean = .7f; bdHand(0, 138.5f, BD_GY - 6); bdHand(1, 140.5f, BD_GY - 7);
        if (a.t > .32f) { bm.carry = true; bm.bar = {139.5f, BD_GY - 6.5f, -.25f}; bdCrateKick = .15f; sa_play(SA_CRATE); a.ph = 1; a.t = 0; }
        return false;
      }
      bp.crouch = max(0.f, .3f * (1 - a.t * 3)); return a.t > .3f;
    }
    case A_WAIT: return a.t > a.dur;
    case A_WATCH:                            // looks at his wristwatch (taps a foot when a big change is coming)
      bdWatchArms(); if ((a.flags & F_TAP) && fmodf(a.t, 1) < .5f) bp.kick = true;
      return a.dur > 0 && a.t > a.dur;
    case A_WAVE: bp.front = true; bdWaveArm(a.t); return a.t > a.dur;
    case A_YAY: { BdFr fr = bdFrame(); bp.front = true; bp.eyes = 2;
      float up = min(1.f, a.t * 6);
      bdHand(1, fr.sh.x + 2 + 3.5f * up, fr.sh.y + 6 - 13.5f * up + max(0.f, sinf(a.t * 18)) * 1.2f);
      if (a.ph == 0 && a.t > .15f) { a.ph = 1; bdSparks(fr.sh.x + 5.5f, fr.sh.y - 9, 5, T->acc); sa_play(SA_YAY); }
      return a.t > .8f; }
    case A_STRETCH: { BdFr fr = bdFrame(); bp.front = true; bp.eyes = 1;
      float s = min(1.f, a.t * 3);
      bdHand(0, fr.sh.x - 3 - 2.5f * s, fr.sh.y + 8 - 15.5f * s); bdHand(1, fr.sh.x + 3 + 2.5f * s, fr.sh.y + 8 - 15.5f * s);
      bp.lean = -.08f * s; return a.t > 1.8f; }
    case A_LOOK: if (a.ph == 0 && a.t > 1.1f) { a.ph = 1; bm.face = -bm.face; } return a.t > 2.4f;
    case A_LEAN: { bm.face = -1; BdFr fr = bdFrame();   // leaning on the side of a digit, arms crossed
      bp.lean = -.22f; bp.legs = L_CROSS;
      bdHand(0, fr.sh.x + bm.face * 2.4f, fr.sh.y + 3.4f); bdHand(1, fr.sh.x + bm.face * 1.2f, fr.sh.y + 4);
      return a.t > a.dur; }
    case A_POLISH: { BdBar sp = bdSlot(a.d, a.s); bm.face = 1;
      if (a.ph == 0 && a.t > .5f) { a.ph = 1; sa_play(SA_SPARKLE); }
      bp.crouch = bdCl((9.5f - (BD_GY - sp.y)) / 6, 0, 1); bdHand(1, sp.x + sinf(a.t * 13) * 3.5f, sp.y + 1);
      if (random(100) < 8) bdPart(1, sp.x + frnd(-6, 6), sp.y + frnd(-3, 3), 0, -8, .35f, COL_WHITE, 0);
      return a.t > 2.8f; }
    case A_SIT: {                            // jumps up and sits on top of a digit, legs dangling
      if (a.ph == 0) { bp.crouch = .55f; if (a.t > .18f) { bm.surf = BD_DH; bdJump(BD_DH + 6); sa_play(SA_JUMP); a.ph = 1; } return false; }
      if (a.ph == 1) { if (bm.air) return false; a.ph = 2; a.t = 0; }
      if (!bdSlots[a.d * 7]) { bm.surf = 0; bm.air = true; bm.vy = 0; return true; }   // his seat was taken away
      bp.legs = L_SIT; bp.front = true; bp.kick = true;
      BdFr fr = bdFrame();
      if (a.wave > 0) { a.wave -= dt; bdWaveArm(a.t); }
      else { bdHand(0, fr.hx - 4, fr.hy + .5f); bdHand(1, fr.hx + 4, fr.hy + .5f); }
      float lk = sinf(a.t * .7f); bp.hdx = lk > .6f ? 1.2f : lk < -.6f ? -1.2f : 0;
      if (a.t > a.dur) { bdClear(); bdPush(bdMk(A_HOP)); }   // always climb back down
      return false; }
    case A_HOP:
      if (a.ph == 0) { bp.legs = L_STAND; bp.front = true; if (a.t > .15f) { bm.surf = 0; bm.vy = 70; bm.air = true; a.ph = 1; } return false; }
      return !bm.air;
    case A_SLEEP:                            // kneels, then lies down curled up
      bp.eyes = 1;
      if (a.t < .35f) { bp.crouch = 1; bp.front = true; return false; }
      bp.legs = L_LIE;
      if ((a.zt -= dt) <= 0) {
        a.zt = 1.1f; bdPart(3, bm.x - 5, BD_GY - 11, 6, -9, 2.2f, 0, 0);
        if ((++a.ph % 3) == 1 && !nightNow) sa_play(SA_SNORE);
      }
      return false;
    case A_GETUP: bp.front = true; if (a.t < .2f) bp.legs = L_LIE; bp.crouch = a.t < .45f ? 1 : 0; if (a.t < .4f) bp.eyes = 1; return a.t > .55f;
    case A_STARTLE:
      if (a.ph == 0) { bdEmote('!', 1.2f); bdJump(7); sa_play(SA_STARTLE); a.ph = 1; }
      bp.front = true; bdHand(0, bm.x - 6, fy - 22); bdHand(1, bm.x + 6, fy - 22);
      return !bm.air && a.t > .5f;
    case A_UMB:                              // waits out the rain under an umbrella, looking up now and then
      bp.umb = true; bp.hdy = fmodf(a.t, 5) < 1.2f ? -1 : 0;
      if (fmodf(a.t, 7) > 6) bm.face = (fmodf(a.t, 14) > 7) ? 1 : -1;
      return a.t > a.dur || bdWeather() == 0 || bdWeather() == 4;
    case A_KITE: {                           // flies a kite on a long string
      BdFr fr = bdFrame(); bm.face = 1;
      if (!bdKite.on || bdKite.lost) { bdKite = {true, false, false, bm.id, fr.sh.x + 4, fr.sh.y - 5, 0, 0, 0}; sa_play(SA_KITE); }
      bdKite.reel = a.t > a.dur;
      bdHand(1, fr.sh.x + 4.5f, fr.sh.y - 4.5f); bp.lean = -.12f; bp.hdy = -.8f;
      if (bdKite.reel && fabsf(bdKite.x - bm.hand[1].x) < 3 && fabsf(bdKite.y - bm.hand[1].y) < 3) { bdKite.on = false; return true; }
      return false; }
    case A_PLANE: {                          // folds and throws a paper plane
      BdFr fr = bdFrame();
      if (a.ph == 0) { bdHand(1, fr.sh.x - bm.face * 3.5f, fr.sh.y - 2.5f); bp.lean = -.12f;
        if (a.t > .45f) { a.ph = 1; a.t = 0; bdPlane = {true, bm.face, fr.sh.x + bm.face * 4.5f, fr.sh.y - 3, fr.sh.y - 3, 0, 0}; sa_play(SA_PLANE); }
        return false; }
      bdHand(1, fr.sh.x + bm.face * 6.5f, fr.sh.y - 3.5f); bp.hdy = -1;
      return a.t > 1.8f; }
    case A_FIRE: {                           // on the hour: three rockets from the crate
      bm.face = 1;
      if (a.ph == 0) { bp.crouch = .6f; bp.lean = .6f; bdHand(1, 137, BD_GY - 9);   // light the fuse
        if (random(100) < 30) bdPart(1, 137 + frnd(-1, 1), BD_GY - 10, frnd(-10, 10), frnd(-20, -5), .2f, T->acc);
        if (a.t > .7f) { a.ph = 1; a.t = 0; a.d = 0; } return false; }
      bp.front = a.t > .3f; bp.hdy = -1.6f; bp.eyes = 2;      // step back and watch
      if (a.d < 3 && a.t > .25f + a.d * .7f) {
        BdRocket& r = bdRk[a.d]; uint16_t cs[3] = {T->pri, T->acc, COL_WHITE};
        r = {(float)(BD_CCX + (int)random(-3, 4)), (float)BD_CTOP, -frnd(18, 48), -frnd(118, 136), true, cs[a.d]};
        bdCrateKick = .15f; a.d++; sa_play(SA_ROCKET);
      }
      if (a.t > 2.6f) { BdFr fr = bdFrame(); bdHand(0, fr.sh.x - 5, fr.sh.y - 6); bdHand(1, fr.sh.x + 5, fr.sh.y - 6); }
      return a.t > 3.6f; }
  }
  return true;
}

// ── the worker's brain: work first, get ready before the minute, otherwise idle
static void bdPickIdle(bool sleepy) {
  if (sleepy) { if (random(4) == 0) bdPush(bdMk(A_STRETCH, F_IDLE)); bdWalk(BD_DX[0] + BD_DW / 2 + 1, F_IDLE); bdPush(bdMk(A_SLEEP, F_IDLE)); return; }
  int wx = bdWeather();
  if (wx >= 1 && wx <= 3 && random(10) < 7) { bdWalk(frnd(20, 118), F_IDLE); bdPush(bdMk(A_UMB, F_IDLE, frnd(8, 16))); return; }
  int seats[4], ns = 0; for (int d = 0; d < 4; d++) if (bdSlots[d * 7] && bdTgt[d] >= 0) seats[ns++] = d;
  int r = random(1000);                      // weights: wander 3, sit 2.2, lean 1.6, watch 1, stretch 1, wave .8, polish 1.4, look 1.2, kite 1.3, plane 1.1
  if (wx == 0 && random(1000) < 130) { bdWalk(frnd(8, 75), F_IDLE); bdPush(bdMk(A_KITE, F_IDLE, frnd(9, 14))); return; }
  if (random(1000) < 110) { bdPush(bdMk(A_PLANE, F_IDLE)); return; }
  if ((r -= 247) < 0) { bdWalk(frnd(8, 124), F_IDLE); bdPush(bdMk(A_LOOK, F_IDLE)); }
  else if ((r -= 181) < 0) { if (ns) { BdAct a = bdMk(A_SIT, F_IDLE, frnd(7, 13)); a.d = seats[random(ns)]; bdWalk(BD_DX[a.d] + BD_DW / 2.f, F_IDLE); bdPush(a); } else bdPush(bdMk(A_LOOK, F_IDLE)); }
  else if ((r -= 132) < 0) { bdWalk(BD_DX[1 + random(3)] - 2.5f, F_IDLE); bdPush(bdMk(A_LEAN, F_IDLE, frnd(4, 7))); }
  else if ((r -= 83) < 0)  bdPush(bdMk(A_WATCH, F_IDLE, 1.8f));
  else if ((r -= 83) < 0)  bdPush(bdMk(A_STRETCH, F_IDLE));
  else if ((r -= 66) < 0)  bdPush(bdMk(A_WAVE, F_IDLE, 1.6f));
  else if ((r -= 116) < 0) {
    int d = random(4), s = -1; for (int c : {6, 1, 5, 2, 4}) if (bdSlots[d * 7 + c]) { s = c; break; }
    if (s < 0) bdPush(bdMk(A_LOOK, F_IDLE));
    else { BdAct a = bdMk(A_POLISH, F_IDLE); a.d = d; a.s = s; bdWalk(bdSlot(d, s).x - 5, F_IDLE); bdPush(a); }
  }
  else bdPush(bdMk(A_LOOK, F_IDLE));
}
static void bdBrain(int sec, bool sleepy) {
  int dc = bdDiffN(bdTgt), d, s;
  if (dc > 0) {
    if (!bm.working) { bm.working = true; bm.workN = dc; bm.run = dc >= 6; if (bm.run) bdEmote('!', .8f); }
    if (bm.carry) {                          // carrying: put it where a bar is missing, else back into the crate
      if (bdScan(bdTgt, false, &d, &s)) { bdWalk(bdSlot(d, s).x); bdReach(d, s, false); } else bdPush(bdMk(A_THROW));
    } else if (bdScan(bdTgt, true, &d, &s)) { bdWalk(bdSlot(d, s).x); bdReach(d, s, true); }
    else { bdWalk(BD_FETCH); bdPush(bdMk(A_FETCH)); }
    return;
  }
  if (bm.working) {
    bm.working = false; bm.run = false; bdRelease();
    if (bm.workN >= 6) bdConfetti();          // a big rebuild ends in confetti
    if (bm.carry) { bdPush(bdMk(A_THROW)); return; }
    bdPush(bdMk(A_YAY));
    if (bdMin == 0 && !sleepy && R.timeSynced && bdFireHour != bdHour) { bdFireHour = bdHour; bdWalk(BD_FETCH); bdPush(bdMk(A_FIRE)); }
    else if (bm.workN >= 6) bdPush(bdMk(A_WAVE, F_IDLE, 1));
    return;
  }
  if (!sleepy && sec >= 52 && bdDiffN(bdNxt) > 0) {   // walk to the first job of the next minute and wait
    float x = bdScan(bdNxt, true, &d, &s) ? bdSlot(d, s).x : BD_FETCH;
    bdWalk(x, F_IDLE | F_PRE); bdPush(bdMk(A_WATCH, F_IDLE | F_PRE | (bdDiffN(bdNxt) >= 6 ? F_TAP : 0)));
    return;
  }
  bdPickIdle(sleepy);
}
void bdTap() {
  bdUse(false);
  if (baOn && ba.type == A_SLEEP) { bdClear(); bdPush(bdMk(A_STARTLE)); bdPush(bdMk(A_WAIT, F_IDLE, 2.5f)); return; }
  if (baOn && ba.type == A_SIT) { ba.wave = 1.6f; return; }
  if (bm.working || bm.air || (baOn && ba.type == A_FIRE)) { bdEmote('!', .9f); return; }
  bdClear(); bdPush(bdMk(A_WAVE, F_IDLE, 1.6f)); bdPush(bdMk(A_WAIT, F_IDLE, .4f));
}

// ── shared animation: physics, pose smoothing, hands (works on bm / bp) ─────
static void bdAnimate(float dt, float g) {
  float s = bm.sc;
  if (bm.air) {
    bm.vy -= g * dt; bm.h += bm.vy * dt; bm.x += bm.vx * dt;
    if (bm.vy < 0 && bm.h <= bm.surf) { bm.h = bm.surf; bm.air = false; bm.vy = 0; bm.vx = 0; bm.land = .14f; if (bm.world) bdDust(bm.x, BD_GY - bm.h, 4); }
  }
  if (bm.land > 0) { bm.land -= dt; bp.crouch = max(bp.crouch, .45f * (bm.land / .14f)); }
  bm.legs = bp.legs ? bp.legs : bm.air ? L_AIR : bm.moving ? L_WALK : (bp.kick && !bp.front) ? L_TAP : bp.front ? L_FRONT : L_STAND;
  bm.front = bp.front; bm.kick = bp.kick; bm.umb = bp.umb; bm.eyes = bp.eyes;
  bm.shiver += ((bp.shiver) - bm.shiver) * min(1.f, dt * 4);
  float k = 1 - expf(-dt * 14), kh = 1 - expf(-dt * 20);
  bm.crouch += (bp.crouch - bm.crouch) * k; bm.lean += (bp.lean - bm.lean) * k;
  bm.hdx += (bp.hdx - bm.hdx) * k; bm.hdy += (bp.hdy - bm.hdy) * k;
  if (bm.carry) {                           // the carried bar leads, the hands follow it
    BdBar bt = bp.barSet ? bp.bar : bdChest(); float kb = 1 - expf(-dt * 18);
    bm.bar.x += (bt.x - bm.bar.x) * kb; bm.bar.y += (bt.y - bm.bar.y) * kb; bm.bar.ang += (bt.ang - bm.bar.ang) * (1 - expf(-dt * 12));
    bdGrips(bm.bar, bm.hand);
    return;
  }
  BdFr fr = bdFrame();
  if (bm.umb && !bp.hs[0]) bdHand(0, fr.sh.x + bm.face * 2.2f * s, fr.sh.y - 1.5f * s);   // umbrella hand
  for (int i = 0; i < 2; i++) {
    BdPt tg = bp.hand[i];
    if (!bp.hs[i]) {
      if (bm.front) tg = s < .8f ? BdPt{fr.sh.x + (i ? 2.8f : -2.8f), fr.sh.y + 3.4f} : BdPt{fr.sh.x + (i ? 3.2f : -3.2f) * s, fr.sh.y + 8 * s};   // small: arms held out so they read
      else tg = {fr.sh.x + bm.face * (bm.moving ? -sinf(bm.ph + i * PI) * 2.8f : (i ? 1.f : -.3f)) * s, fr.sh.y + 8.6f * s};
    }
    bm.hand[i].x += (tg.x - bm.hand[i].x) * kh; bm.hand[i].y += (tg.y - bm.hand[i].y) * kh;
  }
  if ((bm.blink -= dt) < 0) bm.blink = frnd(2.5f, 5.5f);
  if (bm.emoteT > 0) bm.emoteT -= dt;
}

// ── sky life: update ────────────────────────────────────────────────────────
void bdKiteLose() { if (bdKite.on) bdKite.lost = true; }
static int bdCloudsFor(int wx) { return wx == 0 ? 1 : 3; }
static bool bdPerchValid(const BdBird& b) {
  BdMan& w = crew[0].m;
  if (b.pk == PK_DIGIT) return bdSlots[b.pd * 7];
  if (b.pk == PK_HAT) return w.legs != L_LIE && !w.umb && !w.air;
  return true;
}
static BdPt bdPerchPos(const BdBird& b) {
  if (b.pk == PK_DIGIT) return {b.px, (float)BD_TOP};
  if (b.pk == PK_CRATE) return {b.px, BD_CTOP + 3.f};
  bdUseC(0); BdFr fr = bdFrame(); return {fr.head.x, fr.head.y - 4.5f};
}
static void bdScare(BdBird& b) {
  if (b.st == B_AWAY || b.st == B_FLEE) return;
  b.st = B_FLEE; b.face = b.x < 80 ? -1 : 1; b.tx = b.face > 0 ? 175 : -15; b.ty = frnd(-10, 8); b.wait = frnd(10, 30);
  sa_play(SA_BIRD_OUT);
}
static bool bdCalm() { BdCrew& c = crew[0]; if (!c.hasCur) return true; uint8_t t = c.cur.type;
  return t == A_LOOK || t == A_WAIT || t == A_WATCH || t == A_LEAN || t == A_SIT || t == A_UMB; }
static void bdSkyUpdate(float dt, bool sleepy) {
  int wx = bdWeather(), kind = wx == 0 ? 0 : wx == 4 ? 1 : 2;
  if (kind != bdCloudKind) { bdCloudKind = kind; bdNCloud = bdCloudsFor(wx);
    for (int i = 0; i < bdNCloud; i++) bdClouds[i] = {frnd(0, W), frnd(8, 26), frnd(.8f, 1.25f), frnd(1, 2.5f)}; }
  for (int i = 0; i < bdNCloud; i++) { BdCloud& c = bdClouds[i]; c.x += c.v * dt; if (c.x > 177) { c.x = -17; c.y = frnd(8, 26); } }
  BdMan& w = crew[0].m;
  for (int bi = 0; bi < 2; bi++) {          // two birds land on the digits, the crate or his hat, and flee when he comes
    BdBird& b = bdBirds[bi]; BdBird& o = bdBirds[1 - bi];
    b.t += dt; b.flap += dt * 22;
    if (b.st == B_AWAY) {
      if (sleepy || wx || (b.wait -= dt) > 0) continue;
      struct Spot { uint8_t pk; int8_t d; } sp[8]; int n = 0; bool oOn = o.st != B_AWAY && o.st != B_FLEE;
      for (int d = 0; d < 4; d++) if (bdSlots[d * 7] && !(oOn && o.pk == PK_DIGIT && o.pd == d)) sp[n++] = {PK_DIGIT, (int8_t)d};
      if (!(oOn && o.pk == PK_CRATE)) sp[n++] = {PK_CRATE, 0};
      if (!w.working && !w.air && w.legs != L_LIE && !(oOn && o.pk == PK_HAT)) { sp[n++] = {PK_HAT, 0}; sp[n++] = {PK_HAT, 0}; }
      if (!n) { b.wait = 5; continue; }
      Spot s2 = sp[random(n)]; b.pk = s2.pk; b.pd = s2.d;
      b.px = s2.pk == PK_DIGIT ? BD_DX[s2.d] + BD_DW / 2.f + frnd(-4.5f, 4.5f) : BD_CX0 + frnd(4, 17);
      b.face = random(2) ? 1 : -1; b.x = b.face > 0 ? -8 : 168; b.y = frnd(4, 25); b.st = B_FLY;
      continue;
    }
    if (b.st == B_FLY) {
      if (!bdPerchValid(b)) { bdScare(b); continue; }
      BdPt pp = bdPerchPos(b); float dx = pp.x - b.x, dy = pp.y - b.y, d = sqrtf(dx * dx + dy * dy);
      b.face = dx >= 0 ? 1 : -1; float v = min(d, 47 * dt);
      b.x += dx / max(d, .01f) * v; b.y += dy / max(d, .01f) * v + sinf(b.t * 6) * .2f;
      if (d < 1) {
        b.st = B_PERCH; b.t = 0;
        if (b.pk == PK_HAT) { BdMan* m0 = bdM; bdUseC(0); bdEmote('!', .8f); bdM = m0; sa_play(SA_BIRD_HAT); }
        else sa_play(SA_BIRD_IN);
      }
      continue;
    }
    if (b.st == B_PERCH) {
      if (!bdPerchValid(b) || sleepy || wx) { bdScare(b); continue; }
      BdPt pp = bdPerchPos(b); b.x = pp.x; b.y = pp.y;
      if (b.pk == PK_HAT) { if (w.working || w.air || w.moving || !bdCalm()) bdScare(b); }
      else if ((w.working || w.air) && fabsf(w.x - b.x) < 15) bdScare(b);
      if (b.hop > 0) b.hop -= dt; else if (frnd(0, 1) < dt * .35f) b.hop = .25f;
      if (b.peck > 0) b.peck -= dt; else if (frnd(0, 1) < dt * .5f) b.peck = .3f;
      if (frnd(0, 1) < dt * .3f) b.face = -b.face;
      continue;
    }
    float dx = b.tx - b.x, dy = b.ty - b.y, d = max(sqrtf(dx * dx + dy * dy), .01f), v = 80 * dt;
    b.x += dx / d * v; b.y += dy / d * v; if (d < 3) b.st = B_AWAY;
  }
  if (bdKite.on) {
    bdKite.t += dt;
    if (bdKite.lost) { bdKite.vy -= 15 * dt; bdKite.vx += 10 * dt; bdKite.x += bdKite.vx * dt; bdKite.y += bdKite.vy * dt; if (bdKite.y < -15 || bdKite.x > 175) bdKite.on = false; }
    else {
      float tx = bdKite.reel ? w.hand[1].x : min(w.x + 45 + sinf(bdKite.t * .5f) * 11, 152.f);
      float ty = bdKite.reel ? w.hand[1].y : 15 + sinf(bdKite.t * .9f) * 5 + sinf(bdKite.t * 2.3f) * 1.5f;
      float kk = bdKite.reel ? 8 : 2.2f;
      bdKite.vx += ((tx - bdKite.x) * kk - bdKite.vx * 2.2f) * dt; bdKite.vy += ((ty - bdKite.y) * kk - bdKite.vy * 2.2f) * dt;
      bdKite.x += bdKite.vx * dt; bdKite.y += bdKite.vy * dt;
      if (sleepy) bdKite.lost = true;
    }
  }
  if (bdPlane.on) {
    float ox = bdPlane.x, oy = bdPlane.y; bdPlane.t += dt;
    bdPlane.x += bdPlane.f * 52 * dt;
    bdPlane.y = bdPlane.y0 - 39 * sinf(min(bdPlane.t * 1.05f, 1.5f)) + max(0.f, bdPlane.t - 1.4f) * 16 + sinf(bdPlane.t * 4);
    bdPlane.a = atan2f(bdPlane.y - oy, bdPlane.x - ox);
    if (bdPlane.x < -10 || bdPlane.x > 170 || bdPlane.y > BD_GY) bdPlane.on = false;
  }
}

static void bdUpdate(float dt, int sec, bool sleepy) {
  bdUse(false);
  if (baOn && (ba.flags & F_IDLE) && (bdDiffN(bdTgt) > 0 || (!(ba.flags & F_PRE) && !sleepy && sec >= 52 && bdDiffN(bdNxt) > 0))) bdInterrupt();
  memset(&bp, 0, sizeof bp); bm.moving = false;
  for (int guard = 0; guard < 4; guard++) {
    if (!baOn) { if (!bqn) bdBrain(sec, sleepy); if (bqn) { ba = bq[0]; memmove(bq, bq + 1, (bqn - 1) * sizeof(BdAct)); bqn--; baOn = true; } }
    if (!baOn) break;
    ba.t += dt;
    if (bdStep(ba, dt, sleepy)) { baOn = false; memset(&bp, 0, sizeof bp); bm.moving = false; continue; }
    break;
  }
  int wx = bdWeather();
  { Wx w = wxCopy(); if (w.valid && !bdWxMode && w.t <= 3 && !bm.working && !bm.moving) bp.shiver = 1; }   // cold: he shivers while idle
  if (wx == 4 && !bm.working && !bm.moving) bp.shiver = 1;
  bdAnimate(dt, BD_G);
  for (auto& f : bdFly) if (f.on) {
    f.t += dt; f.vy += BD_G * dt; f.x += f.vx * dt; f.y += f.vy * dt; f.ang += f.va * dt;
    if (f.t >= f.T) { f.on = false; bdCrateKick = .15f; bdDust(f.x, BD_CTOP, 3); sa_play(SA_CRATE); }
  }
  for (auto& r : bdRk) if (r.on) {          // rockets: rise with a spark trail, burst near the top of their arc
    r.vy += 140 * dt; r.x += r.vx * dt; r.y += r.vy * dt;
    if (random(100) < 70) bdPart(1, r.x, r.y + 1, frnd(-6, 6), frnd(4, 16), .3f, C565(255, 200, 120), 40);
    if (r.vy > -22 || r.y < 14) {
      r.on = false; sa_play(SA_BOOM);
      for (int i = 0; i < 26; i++) { float a = i * 2 * PI / 26 + frnd(-.1f, .1f), v = frnd(26, 46);
        bdPart(1, r.x, r.y, cosf(a) * v, sinf(a) * v, frnd(.8f, 1.3f), i & 1 ? r.col : mixc(r.col, COL_WHITE, 140), 34); }
    }
  }
  for (auto& p : bdP) if (p.k) {
    p.t += dt; p.x += p.vx * dt; p.y += p.vy * dt; p.vy += p.g * dt;
    if (p.k == 5) p.x += sinf(p.t * 5 + p.vx) * 12 * dt - p.vx * dt;   // confetti flutters (vx holds its phase)
    if (p.t >= p.life) p.k = 0;
  }
  if (bdCrateKick > 0) bdCrateKick -= dt;
  bdSkyUpdate(dt, sleepy);
}

// ── weather above the digits: rain and snow land on whatever is there ──────
static void bdBuildSurface() {               // highest solid pixel in every column (content y)
  for (int x = 0; x < W; x++) bdSurf[x] = BD_GY;
  for (int d = 0; d < 4; d++) for (int s = 0; s < 7; s++) if (bdSlots[d * 7 + s]) {
    BdBar b = bdSlot(d, s); bool v = b.ang > 1; int x0 = (int)(b.x - (v ? 2.5f : 8.5f)), w = v ? 5 : 17, y0 = (int)(b.y - (v ? 8.5f : 2.5f));
    for (int x = max(0, x0 + 1); x < min(W, x0 + w - 1); x++) bdSurf[x] = min<int16_t>(bdSurf[x], y0);
  }
  for (int x = BD_CX0; x < BD_CX1; x++) bdSurf[x] = min<int16_t>(bdSurf[x], BD_CTOP + 3);
  bdUse(false); BdFr fr = bdFrame();
  if (bm.umb) {                              // the umbrella canopy
    float cx = fr.sh.x + bm.face * 2.2f, cy = fr.head.y - 6;
    for (int x = (int)(cx - 8); x <= (int)(cx + 8); x++) if (x >= 0 && x < W) { float dx = x - cx; bdSurf[x] = min<int16_t>(bdSurf[x], (int16_t)(cy - sqrtf(max(0.f, 64 - dx * dx)) * .7f)); }
  } else for (int x = (int)fr.head.x - 3; x <= (int)fr.head.x + 3; x++) if (x >= 0 && x < W) bdSurf[x] = min<int16_t>(bdSurf[x], (int16_t)(fr.head.y - 3));
}
static void bdWeatherStep(float dt, int wx) {
  bdBuildSurface();
  bool snow = wx == 4; int rate = wx == 1 ? 22 : wx == 2 ? 60 : wx == 3 ? 110 : wx == 4 ? 16 : 0;
  float spawn = rate * dt; while (spawn > 0) {
    if (spawn < 1 && frnd(0, 1) > spawn) break; spawn -= 1;
    for (auto& d : bdDrops) if (!d.on) { d = {frnd(-10, W), frnd(-6, 4), snow ? frnd(12, 20) : frnd(130, 165), frnd(0, 6.28f), true}; break; }
  }
  for (auto& d : bdDrops) if (d.on) {
    if (snow) { d.ph += dt * 2; d.x += sinf(d.ph) * 8 * dt; } else d.x += d.vy * .12f * dt;
    d.y += d.vy * dt;
    int ix = (int)d.x; if (ix < 0 || ix >= W) { if (d.y > 20) d.on = false; continue; }
    if (d.y >= bdSurf[ix]) {
      d.on = false;
      if (snow) { if (bdSnowY[ix] != bdSurf[ix]) { bdSnowY[ix] = bdSurf[ix]; bdSnowD[ix] = 0; } bdSnowD[ix] = min(3.f, bdSnowD[ix] + .55f); }
      else for (int i = 0; i < 2; i++) bdPart(4, d.x, bdSurf[ix] - 1, frnd(-18, 18), frnd(-22, -8), .16f, 0, 160);
    }
  }
  for (int x = 0; x < W; x++) {             // snow falls off when the bar under it moves, melts when it stops snowing
    if (bdSnowD[x] <= 0) continue;
    if (bdSnowY[x] != bdSurf[x]) { if (bdSnowD[x] > .8f) bdPart(2, x, bdSnowY[x] - 1, frnd(-6, 6), 0, .5f, 0, 120); bdSnowD[x] = 0; continue; }
    if (!snow) bdSnowD[x] -= dt * .05f;
  }
  if (wx == 3) { if (bdFlash > 0) bdFlash -= dt; else if (random(1000) < 3) { bdFlash = .3f; if (S.leds && !nightNow) ledFlash(255, 220, 0); if (!nightNow) sa_play(SA_THUNDER); } }
  else bdFlash = 0;
}
static void bdDrawWeather(int wx) {
  uint16_t drop = bdSkyOn ? C565(50, 90, 160) : mixc(C565(170, 205, 255), bdBg(40), 190), snowC = C565(236, 240, 250);
  for (auto& d : bdDrops) if (d.on) {
    if (wx == 4) spr.drawPixel((int)d.x, (int)d.y, snowC);
    else spr.drawFastVLine((int)d.x, (int)d.y - 3, 3, drop);
  }
  for (int x = 0; x < W; x++) if (bdSnowD[x] >= .5f) { int h = (int)(bdSnowD[x] + .5f); spr.drawFastVLine(x, bdSnowY[x] - h, h, snowC); }
}
// the real sun or moon on a shallow arc above the digits
SunInfo bdSun; int bdSunMin = -1;
static void bdDrawSky(const struct tm& t) {
  if (!R.timeSynced) return;
  if (bdSunMin != t.tm_min) { bdSunMin = t.tm_min; bdSun = sunToday(); }
  if (bdSun.rise < 0 || bdSun.set < 0) return;
  int now = t.tm_hour * 60 + t.tm_min, rise = bdSun.rise, set = bdSun.set;
  bool day = rise < set ? (now >= rise && now < set) : (now >= rise || now < set);
  float span = day ? (set - rise + 1440) % 1440 : (rise - set + 1440) % 1440, from = day ? rise : set;
  float f = ((now - (int)from + 1440) % 1440 + t.tm_sec / 60.f) / max(1.f, span);
  float x = 12 + f * 136, y = 38 - sinf(f * PI) * 24;   // stays clear of the digits
  if (day) {
    uint16_t c = mixc(C565(255, 214, 120), T->pri, 140);
    glow((int)x, (int)y, 8, c, 70); bdDot(x, y, 2.4f, c);
  } else {
    float ph = moonPhase(), lit = (1 - cosf(ph * 2 * PI)) / 2;          // 0 new .. 1 full
    uint16_t c = C565(222, 226, 238), sh = bdBg((int)y);
    bdDot(x, y, 2.6f, c); bdDot(x + (ph < .5f ? -1 : 1) * 5.2f * lit, y, 2.7f, sh);   // the shadow slides off as it fills
  }
}

// ── drawing the man (bm), scaled ────────────────────────────────────────────
static void bdIK(BdPt A, BdPt B, float l1, float l2, float side, BdPt& J, BdPt& E) {   // 2-bone IK; side +-1 picks the bend, 0 = lower joint
  float dx = B.x - A.x, dy = B.y - A.y, d = sqrtf(dx * dx + dy * dy), mx = l1 + l2 - .01f;
  if (d > mx) { B = {A.x + dx / d * mx, A.y + dy / d * mx}; dx = B.x - A.x; dy = B.y - A.y; d = mx; }
  d = max(d, .01f);
  float a = (l1 * l1 - l2 * l2 + d * d) / (2 * d), h = sqrtf(max(0.f, l1 * l1 - a * a)), px = A.x + dx * a / d, py = A.y + dy * a / d;
  BdPt j1 = {px - dy * h / d, py + dx * h / d}, j2 = {px + dy * h / d, py - dx * h / d};
  float s1 = side ? (j1.x - px) * side : j1.y, s2 = side ? (j2.x - px) * side : j2.y;
  J = s1 >= s2 ? j1 : j2; E = B;
}
static void bdBarRot(float x, float y, float ang, uint16_t col, bool outline, uint16_t ol) {
  float ux = cosf(ang) * BD_BL, uy = sinf(ang) * BD_BL;
  if (outline) bdCap(x - ux, y - uy, x + ux, y + uy, BD_BW + 2, ol);
  bdCap(x - ux, y - uy, x + ux, y + uy, BD_BW, col);
  float nx = sinf(ang), ny = -cosf(ang);
  bdCap(x - ux * .8f + nx, y - uy * .8f + ny, x + ux * .8f + nx, y + uy * .8f + ny, 1, mixc(COL_WHITE, col, 128));
}
static void bdSlotBar(int d, int s, uint16_t col, bool hi) {   // slot bars are axis-aligned: plain rounded rects
  BdBar b = bdSlot(d, s); bool v = b.ang > 1;
  int x0 = (int)(b.x - (v ? 2.5f : 8.5f)), y0 = (int)(b.y - (v ? 8.5f : 2.5f)), w = v ? 5 : 17, h = v ? 17 : 5;
  spr.fillRoundRect(x0, y0, w, h, 2, col);
  if (hi) { uint16_t c = mixc(COL_WHITE, col, 110); if (v) spr.drawFastVLine(x0 + 1, y0 + 3, 11, c); else spr.drawFastHLine(x0 + 3, y0 + 1, 11, c); }
}
static void bdDrawLying(uint16_t ol) {        // curled up on his side, breathing
  float s = bm.sc, x = bm.x, y = bm.gy, b = sinf(bdClock * 1.25f) * .45f;
  auto P2 = [&](float a, float c) { return BdPt{x + a * s, y - c * s}; };
  BdPt head = P2(-8, 3.6f), neck = P2(-4.5f, 3.3f + b), hip = P2(3.5f, 2.8f);
  BdPt sg[9][2] = {{neck, hip}, {hip, P2(7, 6)}, {P2(7, 6), P2(10.5f, 1.6f)}, {hip, P2(7.5f, 3.4f)}, {P2(7.5f, 3.4f), P2(11.5f, 1.4f)},
    {neck, P2(-4.5f, 1)}, {P2(-4.5f, 1), P2(-9, 1.2f)}, {neck, P2(-1, 6.2f + b)}, {P2(-1, 6.2f + b), P2(2.5f, 4.4f + b)}};
  float wo = s < .8f ? 2.2f : 3.8f * s, wi = s < .8f ? 1.05f : 1.8f * s;   // the half-size buddy needs thinner lines to read
  for (auto& q : sg) bdCap(q[0].x, q[0].y, q[1].x, q[1].y, wo, ol);
  bdDot(head.x, head.y, 4.8f * s, ol);
  for (auto& q : sg) bdCap(q[0].x, q[0].y, q[1].x, q[1].y, wi, T->txt);
  bdDot(head.x, head.y, max(1.4f, 3.5f * s), T->txt);
  if (s > .8f) spr.fillRect((int)lroundf(head.x) - 2, (int)lroundf(head.y), 2, 1, C565(8, 12, 26));
}
static void bdDrawUmbrella(const BdFr& fr, uint16_t ol) {
  float s = bm.sc, cx = fr.sh.x + bm.face * 2.2f * s, cy = fr.head.y - (s < .8f ? 2.6f : 6 * s), R = 8 * s, vf = s < .8f ? .55f : .7f;
  uint16_t c = T->acc, rib = mixc(COL_WHITE, c, 90);
  bdCap(cx, cy, bm.hand[0].x, bm.hand[0].y + 1.5f * s, max(1.f, 1.2f * s), ol);
  bdCap(cx, cy, bm.hand[0].x, bm.hand[0].y + 1.5f * s, max(.8f, .9f * s), T->sub);
  float px = cx - R, py = cy;
  for (int i = 1; i <= 6; i++) { float a = PI + i * PI / 6, nx = cx + cosf(a) * R, ny = cy + sinf(a) * R * vf;
    bdCap(px, py, nx, ny, max(1.6f, 2.6f * s), c); px = nx; py = ny; }
  if (s > .8f) bdCap(cx, cy - R * .7f, cx, cy - R * .7f - 1.5f, 1, rib);
}
static void bdDrawMan(uint16_t ol) {
  if (bm.legs == L_LIE) { bdDrawLying(ol); return; }
  BdFr fr = bdFrame(); float f = bm.face, s = bm.sc; BdPt hip = {fr.hx, fr.hy}; float fy = fr.fy;
  BdPt L[2][2];                              // [leg][knee, foot]
  auto leg = [&](int i, float fx, float fyy, float side) { bdIK(hip, {fx, fyy}, 6.5f * s, 6 * s, side, L[i][0], L[i][1]); };
  for (int i = 0; i < 2; i++) {
    float sgn = i ? 1.f : -1.f;
    switch (bm.legs) {
      case L_WALK: { float p = bm.ph + i * PI; leg(i, hip.x + f * sinf(p) * 3.2f * s, fy - max(0.f, cosf(p)) * 2.2f * s, f); break; }
      case L_AIR:  { bool up = bm.vy > 0; leg(i, hip.x + (-f * (up ? 2 : 1) + sgn * 1.3f) * s, hip.y + (up ? 8 : 10.5f) * s, f); break; }
      case L_FRONT: leg(i, hip.x + sgn * max(2.f, 2.6f * s), fy, sgn); break;
      case L_CROSS: leg(i, hip.x + f * (i ? .4f : 2.6f) * s, fy, f); break;
      case L_TAP:   leg(i, hip.x + f * (i ? 2.4f : -1) * s, fy - (i && bm.kick ? 1.5f * s : 0), f); break;
      case L_SIT: { float kx = hip.x + sgn * 2.6f * s, ky = hip.y + 1.2f * s;
        L[i][0] = {kx, ky}; L[i][1] = {kx + sgn * .4f * s, ky + (6 - max(0.f, sinf(bdClock * 5 + i * PI)) * 2.4f) * s}; break; }
      default: leg(i, hip.x + f * (i ? 1.6f : -1.2f) * s, fy, f); break;
    }
  }
  BdPt A[2][2];                              // [arm][elbow, hand]
  for (int i = 0; i < 2; i++) bdIK(fr.sh, bm.hand[i], 5 * s, 5 * s, bm.front ? (i ? 1.f : -1.f) : 0, A[i][0], A[i][1]);
  uint16_t ink = T->txt; float wo = s < .8f ? 2.2f : 3.8f * s, wi = s < .8f ? 1.05f : 1.8f * s;   // the half-size buddy needs thinner lines to read
  if (bm.umb) bdDrawUmbrella(fr, ol);
  for (int pass = 0; pass < 2; pass++) {     // dark outline first, so he reads in front of the gold bars
    float w = pass ? wi : wo; uint16_t c = pass ? ink : ol;
    for (int i = 0; i < 2; i++) { bdCap(hip.x, hip.y, L[i][0].x, L[i][0].y, w, c); bdCap(L[i][0].x, L[i][0].y, L[i][1].x, L[i][1].y, w, c); }
    bdCap(hip.x, hip.y, fr.neck.x, fr.neck.y, w, c);
    if (pass && bm.carry) bdBarRot(bm.bar.x, bm.bar.y, bm.bar.ang, T->pri, true, ol);
    for (int i = 0; i < 2; i++) { bdCap(fr.sh.x, fr.sh.y, A[i][0].x, A[i][0].y, w, c); bdCap(A[i][0].x, A[i][0].y, A[i][1].x, A[i][1].y, w, c); }
    if (!pass) {
      bdDot(fr.head.x, fr.head.y, max(2.2f, 4.8f * s), ol);
      if (bm.scarf) {                          // scarf: trails behind him, streams out when he runs or flies
        float back = bm.front ? -1.f : -f, flow = bdCl((bm.moving ? (bm.run ? 1 : .6f) : 0) + (bm.air ? .8f : 0), 0, 1);
        float flap = sinf(bdClock * 14) * (.3f + flow);
        BdPt s1 = {fr.neck.x + back * 3.5f * s, fr.neck.y + (1 + (1 - flow) * 3 + flap * .25f) * s};
        BdPt s2 = {fr.neck.x + back * (4.5f + flow * 3) * s, fr.neck.y + (2 + (1 - flow) * 6 + flap * .5f) * s};
        bdCap(fr.neck.x, fr.neck.y, s1.x, s1.y, max(1.1f, 2.2f * s), bm.scarf); bdCap(s1.x, s1.y, s2.x, s2.y, max(.9f, 1.8f * s), bm.scarf);
      }
    }
  }
  bdDot(fr.head.x, fr.head.y, max(1.45f, 3.5f * s), ink);
  float hx = fr.head.x, hy = fr.head.y;
  if (bm.hat) {                              // hard hat: a dome over the top of the head and a brim
    uint16_t hc = T->pri;
    bdCap(hx - 1.8f * s, hy - 2.4f * s, hx + 1.8f * s, hy - 2.4f * s, max(1.6f, 3.8f * s), hc);
    float l = bm.front ? 4.75f : (f > 0 ? 3.5f : 5.5f), r = bm.front ? 4.75f : (f > 0 ? 5.5f : 3.5f);
    bdCap(hx - l * s, hy - .8f * s, hx + r * s, hy - .8f * s, max(.9f, 1.1f * s), hc);
  }
  if (s > .8f) {                             // face: two dark eye pixels that look where he is going
    uint16_t eye = C565(8, 12, 26);
    float ex[2] = {bm.front ? -1.4f : f * .5f, bm.front ? 1.4f : f * 2.1f};
    bool closed = bm.eyes == E_CLOSED || bm.blink < .13f, happy = bm.eyes == E_HAPPY, wide = bm.eyes == E_WIDE || (bm.emoteT > .5f && bm.emote == '!');
    for (float e : ex) {
      int px = (int)lroundf(hx + e - .5f), py = (int)lroundf(hy - (bm.hat ? 0 : 1));   // under the brim when he wears the hat
      if (wide) spr.fillRect(px, py, 2, 2, eye);
      else if (closed) spr.fillRect(bm.front ? px - (e < 0 ? 1 : 0) : px, py + 1, 2, 1, eye); else spr.fillRect(px, py, 1, 2, eye);
    }
    if (happy && !closed && bm.front) { int mx = (int)lroundf(hx - .5f), my = (int)lroundf(hy + 1.2f);
      spr.drawPixel(mx - 1, my, eye); spr.drawPixel(mx, my + 1, eye); spr.drawPixel(mx + 1, my, eye); }
    if (bm.emoteT > 0 && bm.emote) {
      char e[2] = {bm.emote, 0}; float bob = max(0.f, bm.emoteT - .9f) * 10;
      int ey = (int)(hy - 15 - bob); txt(e, (int)hx - 2, ey, 1, mixc(T->acc, bdBg(ey), (uint8_t)(min(1.f, bm.emoteT * 4) * 255)));
    }
    if (bm.run && bm.working) { float q = fmodf(bdClock, .6f) / .6f;   // a sweat drop when there is a lot to do
      int sy = (int)(hy - 2 + q * 5); bdDot(hx - f * 4.5f, sy, 1, mixc(T->acc, bdBg(sy), (uint8_t)((1 - q) * 255))); }
  }
}
static void bdDrawCrate(bool front) {
  int k = bdCrateKick > 0 ? -1 : 0, top = BD_CTOP + k; uint16_t bg = bdBg(90);
  if (!front) {
    uint16_t ib = mixc(T->dim, bg, 90);
    spr.fillRect(BD_CX0, top, BD_CX1 - BD_CX0, BD_GY - top, ib);
    bdBarRot(139, top - 1, -1.1f, mixc(T->pri, bg, 190), false, bg); bdBarRot(146, top - 2.5f, -.35f, mixc(T->pri, bg, 215), false, bg);
    bdBarRot(152, top - .5f, .95f, mixc(T->pri, bg, 180), false, ib);
    return;
  }
  uint16_t wood = mixc(T->sub, T->dim, 64);
  spr.fillRect(BD_CX0, top + 3, BD_CX1 - BD_CX0, BD_GY - top - 3, mixc(T->dim, bdBg(92), 140));
  spr.drawRect(BD_CX0, top + 3, BD_CX1 - BD_CX0, BD_GY - top - 3, wood);
  spr.drawFastHLine(BD_CX0 + 1, top + 8, BD_CX1 - BD_CX0 - 2, mixc(wood, bg, 180));
  spr.drawLine(BD_CX0 + 2, top + 4, BD_CX1 - 2, BD_GY - 1, mixc(wood, bg, 115));
}

// ── sky life: drawing ───────────────────────────────────────────────────────
static void bdCloudAt(float x, float y, float sc, uint16_t col, uint8_t a) {
  const float c[5][3] = {{-5.5f, 1, 3.5f}, {0, -1.5f, 4.75f}, {5.5f, .5f, 3.75f}, {2, 2.5f, 3}, {-2, 2.5f, 3}};
  for (auto& q : c) bdDot(x + q[0] * sc, y + q[1] * sc, q[2] * sc, col, a);
}
static void bdBirdPass(const BdBird& b, uint16_t col, float g) {   // g = extra thickness (outline pass)
  float f = b.face, x = b.x, y = b.y - (b.hop > 0 ? sinf(b.hop / .25f * PI) * 1.5f : 0);
  if (b.st == B_PERCH) {
    bdCap(x - f * 1.5f, y - 1.75f, x - f * 3.5f, y - 1.25f, .9f + g, col);
    bdDot(x, y - 1.9f, 1.65f + g / 2, col);
    float hx = x + f * 1.6f, hy = y - 3.5f + (b.peck > 0 ? 1.5f : 0);
    bdDot(hx, hy, 1.15f + g / 2, col);
    bdCap(hx + f, hy + .15f, hx + f * 2.1f, hy + .4f, .7f + g, g > 0 ? col : T->acc);
  } else {
    float a = sinf(b.flap);
    bdDot(x, y, 1.3f + g / 2, col); bdDot(x + f * 1.6f, y - .6f, .95f + g / 2, col);
    bdCap(x - f * .5f, y, x - f * 4, y - 3 * a - .5f, .85f + g, col); bdCap(x + f * .5f, y, x + f * 3.5f, y - 3 * a - .5f, .85f + g, col);
  }
}
static void bdDrawAir(bool sleepy) {
  if (bdKite.on) {
    BdPt h = bdKite.lost ? BdPt{bdKite.x - 10, bdKite.y + 15} : crew[0].m.hand[1];
    float mx = (h.x + bdKite.x) / 2, my = (h.y + bdKite.y) / 2 + 5;
    uint16_t str = mixc(T->txt, bdBg((int)my), 170);
    bdCap(h.x, h.y, mx, my, .8f, str); bdCap(mx, my, bdKite.x, bdKite.y + 4.5f, .8f, str);
    int kx = (int)bdKite.x, ky = (int)bdKite.y;
    spr.fillTriangle(kx, ky - 5, kx - 4, ky, kx, ky + 5, C565(255, 90, 110));
    spr.fillTriangle(kx, ky - 5, kx + 4, ky, kx, ky + 5, C565(255, 198, 30));
    for (int i = 1; i <= 3; i++) bdDot(bdKite.x - i * 2.5f, bdKite.y + 5.5f + i * 2 + sinf(bdKite.t * 6 + i), .8f, C565(59, 224, 192));
  }
  if (bdPlane.on) {
    float c = cosf(bdPlane.a), sn = sinf(bdPlane.a);
    auto P2 = [&](float u, float v) { return BdPt{bdPlane.x + u * c - v * sn, bdPlane.y + u * sn + v * c}; };
    BdPt n = P2(4, 0), b1 = P2(-3, -1.75f), b2 = P2(-3, 1.25f), m = P2(-2.5f, 0);
    spr.fillTriangle((int)n.x, (int)n.y, (int)b1.x, (int)b1.y, (int)m.x, (int)m.y, COL_WHITE);
    spr.fillTriangle((int)n.x, (int)n.y, (int)m.x, (int)m.y, (int)b2.x, (int)b2.y, C565(190, 200, 222));
  }
  for (auto& b : bdBirds) if (b.st != B_AWAY) { bdBirdPass(b, C565(10, 14, 28), 1.1f); bdBirdPass(b, sleepy ? T->sub : C565(240, 242, 248), 0); }
}
static void bdTxt(const char* s, int x, int y, uint16_t col, uint8_t datum = TL_DATUM) {   // a dark shadow keeps text readable on the day sky
  if (bdSkyOn) txt(s, x + 1, y + 1, 1, C565(6, 10, 24), datum);
  txt(s, x, y, 1, bdSkyOn ? COL_WHITE : col, datum);
}

// ── recording helpers: a fake clock (with slow motion) and a demo that plays every scene in turn ──
bool bdFake = false; double bdFakeT = 0; float bdScale = 1;
bool bdDemo = false; uint8_t bdDemoStep = 0; float bdDemoT = 0, bdDemoPrevFace = 11; bool bdBuilt = false;
extern uint32_t lastAct; void goPage(int p, int dir);
static void bdTimeTo(int h, int m, int sec) {          // jump the face to this time of today, digits already built
  time_t now = time(nullptr); struct tm lt; localtime_r(&now, &lt);
  lt.tm_hour = h; lt.tm_min = m; lt.tm_sec = sec; bdFakeT = (double)mktime(&lt); bdFake = true;
  bdDigits(h, m, bdTgt); bdSnap(); bdUseC(0); bdClear(); bm.carry = false; bm.working = false; bm.run = false; bdRelease();
  bdFireHour = -1; bdKite.on = false;
}
static void bdDemoNext() {                             // demo: one scene after another, each one sets its own time and weather
  // Long enough to film each one: every scene starts a few seconds before a minute changes.
  static const struct { int8_t h, m, s, wx; uint8_t dur, extra; } SC[] = {
    {10, 14, 42, 1, 35, 0},   // 1 a normal minute: he gets ready, swaps the bars, cheers
    {19, 59, 40, 1, 50, 0},   // 2 rush hour: a big rebuild, confetti, fireworks at 20:00
    {14, 22, 45, 3, 40, 0},   // 3 rain: rebuild in the rain, then the umbrella
    {8, 9, 35, 5, 45, 0},     // 4 snow piles up on the bars, falls off when he moves them
    {11, 31, 5, 1, 25, 1},    // 5 kite
    {11, 31, 5, 1, 25, 2},    // 6 birds land on the digits and his hat
    {11, 31, 5, 1, 12, 3},    // 7 paper plane
    {17, 45, 40, 4, 30, 0},   // 8 storm
    {23, 40, 45, 1, 35, 0},   // 9 night: asleep, gets up for the minute, back to sleep
  };
  const int N = sizeof SC / sizeof SC[0];
  auto& c = SC[bdDemoStep % N]; bdDemoStep++; bdDemoT = c.dur; bdWxMode = c.wx;
  bdTimeTo(c.h, c.m, c.s);
  bdUseC(0);
  if (c.extra == 1) { bdWalk(frnd(15, 60), F_IDLE); bdPush(bdMk(A_KITE, F_IDLE, 11)); }
  if (c.extra == 2) { bdPush(bdMk(A_LEAN, F_IDLE, 14)); for (auto& b : bdBirds) { b.st = B_AWAY; b.wait = frnd(0, 2); } }
  if (c.extra == 3) bdPush(bdMk(A_PLANE, F_IDLE));
}

void faceBuilder(const struct tm& tIn, float secFIn) {
  bdSpace(true);
  uint32_t ms = millis(); wpT = micros();   // console "prof" slots: 0 logic, 1 text+sky, 2 digits, 3 colon+crate+weather, 4 worker, 5 crate front, 6 particles
  float rdt = min(fdt, .05f), dt = rdt * bdScale;
  struct tm t = tIn; float secF = secFIn;
  if (bdDemo) { lastAct = millis(); if ((bdDemoT -= rdt) <= 0) bdDemoNext(); }   // the demo keeps the clock awake, also on battery
  if (bdFake) { bdFakeT += dt; time_t ft = (time_t)bdFakeT; localtime_r(&ft, &t); secF = t.tm_sec + (float)(bdFakeT - floor(bdFakeT)); }
  bdClock = fmodf(bdClock + dt, 32 * PI / 5);   // a whole number of kick and breath cycles, so sinf stays fast
  bdMin = t.tm_min; bdHour = t.tm_hour;
  bdDigits(t.tm_hour, t.tm_min, bdTgt);
  { int m = t.tm_min + 1, h = t.tm_hour; if (m == 60) { m = 0; h = (h + 1) % 24; } bdDigits(h, m, bdNxt); }
  bool sleepy = t.tm_hour >= 23 || t.tm_hour < 7;
  if (!bdSeenMs || ms - bdSeenMs > 1500) {   // face just opened: the time is already built, the worker starts fresh
    bdUseC(0); if (!bdBuilt) { bdSnap(); bdBuilt = true; }   // later wakes keep the old digits: he rebuilds them to the new time
    memset(&crew[0], 0, sizeof crew[0]);
    bm.id = 0; bm.world = true; bm.active = true; bm.hat = true; bm.scarf = C565(255, 154, 61);
    bm.x = 66; bm.face = 1; bm.blink = 3; bm.gy = BD_GY; bm.sc = 1; bm.hand[0] = bm.hand[1] = {66, 85};
    memset(bdClaims, -1, sizeof bdClaims);
    for (auto& f : bdFly) f.on = false;
    for (auto& p : bdP) p.k = 0;
    for (auto& d : bdDrops) d.on = false;
    for (auto& r : bdRk) r.on = false;
    memset(bdBirds, 0, sizeof bdBirds); bdBirds[0].wait = frnd(4, 10); bdBirds[1].wait = 20; bdKite.on = bdPlane.on = false; bdCloudKind = -1;
    for (auto& st : bdStars) st = {(uint8_t)random(2, 158), (uint8_t)random(2, 44), (uint8_t)random(256)};
    bdFireHour = t.tm_min == 0 ? t.tm_hour : -1;
  }
  bdSeenMs = ms;
  bdUpdate(dt, t.tm_sec, sleepy);
  int wx = bdWeather(); bdWeatherStep(dt, wx);
  WP(0);

  // the live sky behind everything: its colour follows the sun's real height (not under the red night theme)
  float elev = R.timeSynced ? solarElevAt(t.tm_hour + t.tm_min / 60.f + t.tm_sec / 3600.f, t.tm_yday) : -20;
  bdSkyOn = bdSkyEnable && R.timeSynced && !nightNow;
  if (bdSkyOn) {
    float grey = wx == 0 ? 0 : wx == 4 ? .4f : wx == 3 ? .7f : .55f;
    skyCols(elev, grey, bdSkyT, bdSkyH); bdGround = mixc(C565(42, 28, 20), bdSkyH, 225);
    spr.fillRectVGradient(0, 0, W, BD_GY, bdSkyT, bdSkyH);
  }
  if (!bdSkyOn || elev < -2 || sleepy) {     // stars: always in dark theme mode, or at dusk/night in live sky mode
    uint32_t q = ms / 250;
    for (auto& st : bdStars) { float a = .25f + .35f * sinf(q * .27f + st.p * .0246f); bdPx(st.x, st.y, sleepy ? T->sub : COL_WHITE, (uint8_t)(255 * a)); }
  }
  if (bdFlash > 0) { uint16_t fl = mixc(C565(200, 210, 255), bdBg(30), (uint8_t)(bdFlash * 300)); spr.fillRect(0, 0, W, BD_GY, fl); }
  bdDrawSky(t);
  if (!sleepy) for (int i = 0; i < bdNCloud; i++)
    bdCloudAt(bdClouds[i].x, bdClouds[i].y, bdClouds[i].s * .5f, wx >= 2 && wx <= 3 ? C565(150, 160, 178) : COL_WHITE, wx >= 2 && wx <= 3 ? 190 : 120);

  // Scenic ground cross-section (grass/snow turf + textured soil + pebbles + blades/flowers)
  {
    float dayF = bdSkyOn ? constrain((elev + 4.f) / 14.f, 0.f, 1.f) : 0.25f;
    uint8_t d8 = (uint8_t)(dayF * 255.f);
    bool snowG = (wx == 4);
    uint16_t grassTop, grassMid, grassBot, soilTop, soilBot, pebHi, pebLo;
    if (nightNow) {
      grassTop = T->pri; grassMid = T->cardHi; grassBot = T->card;
      soilTop = mixc(T->card, COL_BLACK, 180); soilBot = COL_BLACK;
      pebHi = T->cardHi; pebLo = COL_BLACK;
    } else if (snowG) {
      grassTop = mixc(C565(236, 246, 255), C565(118, 136, 168), d8);
      grassMid = mixc(C565(198, 220, 244), C565(88, 106, 138), d8);
      grassBot = mixc(C565(150, 178, 212), C565(64, 80, 110), d8);
      soilTop  = mixc(C565(74, 82, 102),   C565(34, 38, 52), d8);
      soilBot  = mixc(C565(36, 42, 58),    C565(16, 18, 28), d8);
      pebHi    = mixc(C565(106, 116, 138), C565(50, 56, 72), d8);
      pebLo    = mixc(C565(46, 52, 68),    C565(20, 24, 34), d8);
    } else {
      bool wet = (wx >= 1 && wx <= 3);
      uint16_t gDayTop = wet ? C565(68, 154, 78) : C565(108, 202, 86);
      uint16_t gDayMid = wet ? C565(46, 116, 58) : C565(62, 152, 64);
      uint16_t gDayBot = wet ? C565(34, 86, 44)  : C565(44, 112, 48);
      grassTop = mixc(gDayTop, C565(42, 98, 66), d8);
      grassMid = mixc(gDayMid, C565(26, 68, 48), d8);
      grassBot = mixc(gDayBot, C565(18, 48, 36), d8);
      soilTop  = mixc(C565(98, 66, 44), C565(44, 30, 26), d8);
      soilBot  = mixc(C565(48, 30, 20), C565(18, 12, 14), d8);
      pebHi    = mixc(C565(126, 90, 62), C565(62, 44, 38), d8);
      pebLo    = mixc(C565(62, 40, 26),  C565(26, 18, 18), d8);
    }
    // Soil gradient (y = BD_GY+3 .. CH-1)
    spr.fillRectVGradient(0, BD_GY + 3, W, CH - (BD_GY + 3), soilTop, soilBot);
    // Subtle scattered pebbles & strata in the soil
    for (int i = 0; i < 28; i++) {
      uint32_t h = hsh((uint32_t)i * 2654435761u + 17u);
      int px = (int)(h % (W - 3)), py = BD_GY + 5 + (int)((h >> 8) % (CH - BD_GY - 7));
      int pw2 = 1 + (int)((h >> 16) & 1);
      spr.drawFastHLine(px, py, pw2, ((h >> 17) & 1) ? pebHi : pebLo);
    }
    // Grass / snow turf edge (y = BD_GY .. BD_GY+3) with organic uneven lower rim
    spr.drawFastHLine(0, BD_GY,     W, grassTop);
    spr.drawFastHLine(0, BD_GY + 1, W, grassMid);
    spr.drawFastHLine(0, BD_GY + 2, W, grassBot);
    for (int x = 0; x < W; x++) {
      uint32_t h = hsh((uint32_t)x * 131u + 5u);
      if ((h & 3u) == 0) spr.drawPixel(x, BD_GY + 3, grassBot);
      if ((h & 7u) == 1) spr.drawPixel(x, BD_GY + 3, grassMid);
      if (!snowG && !nightNow && (h % 11u) == 0) {
        spr.drawPixel(x, BD_GY - 1, grassTop);
        if ((h & 16u) && wx == 0 && dayF > 0.45f) {
          uint16_t flc = (h & 32u) ? C565(255, 224, 72) : ((h & 64u) ? C565(255, 130, 165) : COL_WHITE);
          spr.drawPixel(x, BD_GY - 2, flc);
        }
      }
    }
  }

  // Date & temperature on the ground (crisp shadow for high readability)
  char ds[20], b[24]; fmtShortDate(ds, sizeof ds, t);
  const int IY = BD_GY + 8;
  uint16_t gTxt = nightNow ? T->txt : C565(245, 240, 226);
  uint16_t gShd = COL_BLACK;
  txt(ds, 5, IY + 1, 1, gShd);
  txt(ds, 4, IY,     1, gTxt);
  Wx w = wxCopy();
  if (w.valid) {
    snprintf(b, sizeof b, "%d", (int)lroundf(w.t));
    degText(b, 157, IY + 1, 1, gShd, TR_DATUM);
    degText(b, 156, IY,     1, gTxt, TR_DATUM);
  }
  // top line: next alarm / running timer, AM/PM
  const char* lab = nullptr; char v[16] = "";
  if (R.pomState == PS_RUN)      { lab = PH_TXT[R.pomPhase]; fmtDur(v, sizeof v, pomRemaining()); }
  else if (R.tmrState == TS_RUN) { lab = g_lang_fr ? "MINUTEUR" : "TIMER"; fmtDur(v, sizeof v, tmrRemaining()); }
  else if (R.swRun)              { lab = g_lang_fr ? "CHRONO" : "STOPWATCH"; fmtDur(v, sizeof v, (int32_t)(swElapsed() / 1000)); }
  else { uint8_t ai = 0; uint32_t n = nowS(), a = alarmNext(n, &ai);
    if (a) { time_t ae = a; struct tm tt; localtime_r(&ae, &tt); fmtHM(v, sizeof v, tt.tm_hour, tt.tm_min, S.h24); lab = alName[ai][0] ? alName[ai] : (g_lang_fr ? "REVEIL" : "ALARM"); } }
  if (lab) { snprintf(b, sizeof b, "%s %s", lab, v); iconBell(7, 7, bdSkyOn ? COL_WHITE : T->sub); bdTxt(b, 14, 4, T->sub); }
  if (!S.h24 && R.timeSynced) bdTxt(t.tm_hour < 12 ? "AM" : "PM", 156, 4, T->sub, TR_DATUM);
  WP(1);

  // digits: faint ghosts where a bar can go, gold bars (with a soft shadow on the day sky) where one is
  for (int d = 0; d < 4; d++) for (int s = 0; s < 7; s++) if (!bdSlots[d * 7 + s]) bdSlotBar(d, s, mixc(T->dim, bdBg(70), 115), false);
  if (bdSkyOn) for (int d = 0; d < 4; d++) for (int s = 0; s < 7; s++) if (bdSlots[d * 7 + s]) {
    BdBar bb = bdSlot(d, s); bool vv = bb.ang > 1;
    spr.fillRoundRect((int)(bb.x - (vv ? 2.5f : 8.5f)) + 1, (int)(bb.y - (vv ? 8.5f : 2.5f)) + 1, vv ? 5 : 17, vv ? 17 : 5, 2, mixc(COL_BLACK, bdBg((int)bb.y), 70));
  }
  for (int d = 0; d < 4; d++) for (int s = 0; s < 7; s++) if (bdSlots[d * 7 + s]) bdSlotBar(d, s, T->pri, true);
  WP(2);
  bool on = secF - floorf(secF) < .5f;       // the colon blinks the seconds
  for (int y : {BD_TOP + 13, BD_TOP + 32}) bdDot(BD_COLX, y, 2.3f, on ? T->pri : mixc(T->pri, bdBg(y), 64));
  bdDrawCrate(false);
  for (auto& f : bdFly) if (f.on) bdBarRot(f.x, f.y, f.ang, T->pri, true, bdBg((int)f.y));
  for (auto& r : bdRk) if (r.on) { bdDot(r.x, r.y, 1.2f, COL_WHITE); bdCap(r.x, r.y, r.x - r.vx * .03f, r.y - r.vy * .03f, 1, r.col); }
  WP(3);
  bdUseC(0); bdDrawMan(bdSkyOn ? C565(10, 14, 28) : bdBg((int)(BD_GY - bm.h - 12)));
  WP(4);
  bdDrawCrate(true);
  bdDrawWeather(wx);
  bdDrawAir(sleepy);
  WP(5);
  for (auto& p : bdP) if (p.k) {
    float a = 1 - p.t / p.life; int px = (int)p.x, py = (int)p.y;
    if (p.k == 1) bdPx(px, py, p.col, (uint8_t)(a * 255));
    else if (p.k == 2) bdDot(p.x, p.y, .6f + p.t * 3, mixc(T->sub, bdBg(py), (uint8_t)(a * 128)));
    else if (p.k == 4) bdPx(px, py, bdSkyOn ? C565(60, 110, 190) : C565(190, 215, 255), (uint8_t)(a * 220));
    else if (p.k == 5) spr.fillRect(px, py, 1 + (int)(1.5f * fabsf(cosf(p.t * 7 + p.vx))), 1, p.col);
    else txt("Z", px, py, 1, mixc(T->sub, bdBg(py), (uint8_t)(min(1.f, a * 1.5f) * 255)));
  }
  bdSkyOn = false;                           // only this face draws on the live sky
  WP(6); wProfN++;
}

// ═══ BUDDY: the worker at half size on the status bar of every page ════════
bool bbHopReq = false; uint32_t bbSeen = 0, bbTapAt = 0; int bbLastPage = -1; float bbIdleT = 0, bbZt = 0; uint8_t bbIdle = 0;
struct BbZ { float x, y, t; bool on; } bbZ[3];
bool buddyHere() { return buddyOn && !(page == P_CLOCK && S.face == 11); }   // on the Builder face he is in the face itself
void buddyTap() { bbTapAt = millis(); bbHopReq = true; }
struct BdErrand; extern float bbDotX; bool buddyBusy();
void buddyDraw(int dotX) {                  // called by drawStatusBar with the x of the current page's dot
  if (!buddyHere()) return;
  bbDotX = dotX;
  if (buddyBusy()) { bbSeen = millis(); return; }   // out on an errand: his dot stays empty
  bdUse(true); uint32_t ms = millis(); float dt = min(fdt, .05f);
  if (!bbSeen || ms - bbSeen > 1500) {      // fresh start: standing on his dot
    memset(&bm, 0, sizeof bm); bm.x = dotX; bm.face = 1; bm.blink = 2; bm.sc = .5f; bm.gy = SB - 1.4f; bm.hat = true;
    bm.hand[0] = bm.hand[1] = {(float)dotX, SB - 6.f};
  }
  bbSeen = ms;
  memset(&bp, 0, sizeof bp); bm.moving = false;
  float dx = dotX - bm.x;
  int wx = bdWeather();
  bool asleep = pw != 0 || nightNow, tapNow = ms - bbTapAt < 1100;
  if (fabsf(dx) > .6f && !bm.air) {         // page changed: hop over to the new dot, run if it is far
    if (fabsf(dx) <= 16) { float v0 = sqrtf(2 * 300 * (2.5f + fabsf(dx) * .12f)); bm.vy = v0; bm.vx = dx / (2 * v0 / 300); bm.air = true; bm.face = dx > 0 ? 1 : -1; }
    else { bm.face = dx > 0 ? 1 : -1; float st = min(fabsf(dx), 80 * dt); bm.x += st * bm.face; bm.ph = fmodf(bm.ph + st * 2 * PI / 6.4f, 2 * PI); bm.moving = true; bp.lean = .2f; }
  } else if (bm.air) {
    bp.front = false;
  } else if (tapNow) {                      // a tap: a little hop and a wave
    if (bbHopReq) { bbHopReq = false; bm.vy = 60; bm.air = true; }
    bp.front = true; bdWaveArm((ms - bbTapAt) / 1000.f);
  } else if (asleep) {
    bp.legs = L_LIE; bp.eyes = 1;
    if ((bbZt -= dt) <= 0) { bbZt = 1.4f; for (auto& z : bbZ) if (!z.on) { z = {bm.x - 3, SB - 6.f, 0, true}; break; } }
  } else if (R.swRun) {                      // stopwatch running: jogging on the spot
    bm.ph = fmodf(bm.ph + dt * 9, 2 * PI); bm.moving = true; bp.lean = .15f;
  } else if (R.tmrState == TS_RUN || R.pomState == PS_RUN) {
    bdWatchArms(); bp.kick = fmodf(bdClock, 1) < .5f;
  } else if (toastMsg[0] && ms - toastAt < toastDur) {
    bp.front = true; bp.hdy = 1.2f;          // looks down at the message
  } else {
    bp.front = true;                         // facing you reads best at this size
    if (wx >= 1 && wx <= 3) { bp.umb = true; bp.crouch = .6f; }   // rain anywhere: umbrella everywhere
    if (wx == 4) bp.shiver = 1;
    if (R.hasBatt && !R.charging && battPct() <= 15) { bp.lean = .35f; bp.hdy = 1; }   // tired
    if ((bbIdleT -= dt) <= 0) { bbIdleT = frnd(3, 7); bbIdle = random(10); if (bbIdle < 4) bm.face = -bm.face; }
    if (bbIdle < 4) bp.hdx = bm.face * 1.2f;   // glances to one side
    if (bbIdle == 9 && bbIdleT > 1.5f) { BdFr fr = bdFrame(); bp.front = true; bp.eyes = 1;   // stretch
      bdHand(0, fr.sh.x - 2.5f, fr.sh.y - 6); bdHand(1, fr.sh.x + 2.5f, fr.sh.y - 6); }
    if (bbIdle == 8 && bbIdleT > 2) { bdWaveArm(bbIdleT); }   // the odd wave
  }
  bdAnimate(dt, 300);
  if (!bm.air && fabsf(dotX - bm.x) < 1.5f) bm.x = dotX;   // land exactly on the dot
  bdSpace(false);
  uint16_t ol = mixc(T->card, T->bgTop, 110);
  bdDrawMan(ol);
  for (auto& z : bbZ) if (z.on) {           // tiny z's rising off him
    z.t += dt; if (z.t > 1.6f) { z.on = false; continue; }
    int zx = (int)(z.x + z.t * 4), zy = (int)(z.y - z.t * 5); uint16_t c = mixc(T->sub, ol, (uint8_t)(255 * (1 - z.t / 1.6f)));
    spr.drawFastHLine(zx, zy, 3, c); spr.drawPixel(zx + 1, zy + 1, c); spr.drawFastHLine(zx, zy + 2, 3, c);
  }
  bdUse(false);
}

// ═══ Page slides: the full-size worker braces against the incoming page and gets shoved along ═══
BdMan bdPull; BdPose bdPullP; uint32_t bpSeen = 0;
void buddyPull(int seam, int dir) {          // seam: screen x of the edge between the pages; dir: transDir
  if (!buddyOn) return;
  BdMan* m0 = bdM; BdPose* p0 = bdMP; bdM = &bdPull; bdMP = &bdPullP;
  uint32_t ms = millis(); float dt = min(fdt, .05f), gy = CH - 3;
  int8_t face = dir > 0 ? 1 : -1; float x = seam - face * 7;
  if (!bpSeen || ms - bpSeen > 120) {       // a new slide: start braced at the edge
    memset(&bm, 0, sizeof bm); bm.sc = 1; bm.gy = gy; bm.face = face; bm.blink = 3; bm.x = x; bm.hat = true; bm.scarf = C565(255, 154, 61);
    bm.hand[0] = {seam - face * .5f, gy - 15}; bm.hand[1] = {seam - face * .5f, gy - 12};
  }
  bpSeen = ms;
  memset(&bp, 0, sizeof bp);
  float sk = x - bm.x; bm.x = x; bm.face = face;
  bm.moving = true; bm.ph = 1.3f;            // legs braced apart, skidding
  bp.lean = .38f; bp.crouch = .25f; bp.eyes = 1;
  bdHand(0, seam - face * .5f, gy - 15); bdHand(1, seam - face * .5f, gy - 12);
  bdAnimate(dt, BD_G);
  bm.hand[0] = bp.hand[0]; bm.hand[1] = bp.hand[1];   // hands stay glued to the page edge
  (void)sk;
  fbP = (uint16_t*)spr.getPointer(); bdOX = 0; bdOY = SB; bdCX0 = 0; bdCX1 = W; bdCY0 = SB; bdCY1 = H;
  vpSet(0, SB, W, CH);
  bdDrawMan(bdBg((int)gy - 12));
  vpReset();
  bdM = m0; bdMP = p0;
}

// ═══ Errands: Buddy leaves his dot, flies to a control, punches or stomps it, and the change happens on impact ═══
// The action runs from loop() (buddyService), never inside a frame, so actions that redraw or restart are safe.
enum : uint8_t { ER_PUNCH, ER_STOMP };
struct BdErrand { bool on = false, hit = false, fire = false; uint8_t kind = 0; float t = 0, tx = 0, ty = 0; void (*fn)(void) = nullptr; } be;
BdMan bdErr; BdPose bdErrP; float bbDotX = 80;
struct EbP { float x, y, vx, vy, t, life; uint16_t col; bool on; } ebP[28]; float ebRing = -1, ebRx = 0, ebRy = 0;
const float ER_OUT = .30f, ER_HOLD = .12f, ER_BACK = .34f;
void buddyService() { if (be.fire) { be.fire = false; if (be.fn) { auto f = be.fn; be.fn = nullptr; f(); } } }
bool buddyBusy() { return be.on; }
// kind ER_PUNCH: (tx, ty) is where the fist lands; ER_STOMP: (tx, ty) is the top edge he lands on. Screen coords.
void buddyErrand(uint8_t kind, int tx, int ty, void (*fn)(void)) {
  if (!buddyOn || pw != 0 || (page == P_CLOCK && S.face == 11)) { fn(); return; }
  if (be.on && !be.hit && be.fn) { auto f = be.fn; be.fn = nullptr; f(); }   // still flying to the last one: do that now
  be.on = true; be.hit = false; be.fire = false; be.kind = kind; be.t = 0; be.tx = tx; be.ty = ty; be.fn = fn;
  BdMan* m0 = bdM; bdM = &bdErr;
  memset(&bm, 0, sizeof bm); bm.sc = .5f; bm.x = bbDotX; bm.gy = SB - 1.4f; bm.blink = 3; bm.face = tx >= bbDotX ? 1 : -1; bm.hat = true; bm.scarf = C565(255, 154, 61);
  bm.hand[0] = bm.hand[1] = {bbDotX, SB - 7.f};
  bdM = m0;
}
static void ebImpact(float x, float y) {
  uint16_t cs[3] = {T->pri, T->acc, COL_WHITE};
  for (int i = 0; i < 14; i++) for (auto& p : ebP) if (!p.on) { float a = frnd(0, 2 * PI), v = frnd(40, 95);
    p = {x, y, cosf(a) * v, sinf(a) * v - 20, 0, frnd(.25f, .45f), cs[i % 3], true}; break; }
  ebRing = 0; ebRx = x; ebRy = y;
  if (S.leds && !nightNow) ledFlash(255, 255, 255);
}
extern uint8_t transSlow;                    // console "slowmo" slows errands too (screenshots)
void buddyErrandDraw() {                     // after everything else in the frame, so he is on top
  float dt = min(fdt, .05f) / transSlow;
  fbP = (uint16_t*)spr.getPointer(); bdOX = 0; bdOY = 0; bdCX0 = 0; bdCX1 = W; bdCY0 = 0; bdCY1 = H;
  if (be.on) {
    BdMan* m0 = bdM; BdPose* p0 = bdMP; bdM = &bdErr; bdMP = &bdErrP;
    memset(&bp, 0, sizeof bp);
    be.t += dt;
    const float s1 = .75f; int8_t face = be.tx >= bbDotX ? 1 : -1;
    BdPt P0 = {bbDotX, SB - 1.4f}, P1, fist = {be.tx, be.ty};
    if (be.kind == ER_PUNCH) {                // where his feet must be for the fist to land on the target, arm straight out
      BdPt sh = {be.tx - face * 9.2f * s1, be.ty}, hip = {sh.x - face * 4.5f * s1, sh.y + 5.35f * s1};
      P1 = {hip.x, hip.y + 11 * s1};
    } else P1 = {be.tx, be.ty};
    BdPt pos; float sc;
    if (be.t < ER_OUT) {                      // the leap: arcs up off the status bar, growing to full size
      float u = be.t / ER_OUT, e = u * u * (3 - 2 * u);
      pos = {P0.x + (P1.x - P0.x) * e, P0.y + (P1.y - P0.y) * e - sinf(PI * u) * 14};
      sc = .5f + (s1 - .5f) * e; bm.vy = u < .5f ? 1 : -1; bp.legs = L_AIR; bm.face = face;
      if (be.kind == ER_PUNCH) { bp.lean = .7f * e; BdFr fr = bdFrame(); bdHand(1, fr.sh.x - face * 3 * sc, fr.sh.y + 2 * sc); bdHand(0, fr.sh.x - face * 4 * sc, fr.sh.y + 4 * sc); }
      else { BdFr fr = bdFrame(); bdHand(0, fr.sh.x - 4 * sc, fr.sh.y - 5 * sc); bdHand(1, fr.sh.x + 4 * sc, fr.sh.y - 5 * sc); }
    } else if (be.t < ER_OUT + ER_HOLD) {     // impact
      if (!be.hit) { be.hit = true; be.fire = true; ebImpact(be.tx, be.ty); if (be.kind == ER_STOMP) bm.land = .14f; }
      pos = P1; sc = s1; bm.face = face;
      if (be.kind == ER_PUNCH) { bp.lean = .7f; bp.legs = L_AIR; bm.vy = -1; BdFr fr = bdFrame(); bdHand(0, fr.sh.x - face * 4 * sc, fr.sh.y + 3 * sc); }
      else { bp.front = true; bp.eyes = 1; bp.crouch = .7f; bp.legs = L_FRONT; BdFr fr = bdFrame(); bdHand(0, fr.sh.x - 5 * sc, fr.sh.y + 3 * sc); bdHand(1, fr.sh.x + 5 * sc, fr.sh.y + 3 * sc); }
    } else {                                  // bounce back up to his dot, shrinking again
      float u = min(1.f, (be.t - ER_OUT - ER_HOLD) / ER_BACK), e = u * u * (3 - 2 * u);
      pos = {P1.x + (P0.x - P1.x) * e, P1.y + (P0.y - P1.y) * e - sinf(PI * u) * 20};
      sc = s1 + (.5f - s1) * e; bm.vy = u < .5f ? 1 : -1; bp.legs = L_AIR; bm.face = P0.x >= P1.x ? 1 : -1; bp.eyes = 2;
      BdFr fr = bdFrame(); bdHand(0, fr.sh.x - 4 * sc, fr.sh.y - 4 * sc); bdHand(1, fr.sh.x + 4 * sc, fr.sh.y - 4 * sc);
      if (u >= 1) { be.on = false; bdBuddy.x = P0.x; bdBuddy.land = .14f; bdBuddy.air = false; bdBuddy.h = 0; }
    }
    if (be.on) {
      bm.x = pos.x; bm.gy = pos.y; bm.h = 0; bm.sc = sc; bm.air = false;
      bdAnimate(dt, 0);
      if (be.kind == ER_PUNCH && be.t >= ER_OUT - .06f && be.t < ER_OUT + ER_HOLD) bm.hand[1] = fist;   // the fist lands exactly
      bdDrawMan(bgAt((int)pos.y - 8));
    }
    bdM = m0; bdMP = p0;
  }
  if (ebRing >= 0) {                         // shock ring
    ebRing += dt; float r = 2 + ebRing * 46; uint8_t a = (uint8_t)max(0.f, 230 * (1 - ebRing / .24f));
    if (ebRing > .24f) ebRing = -1;
    else for (int i = 0; i < 24; i++) { float an = i * 2 * PI / 24; bdPx((int)(ebRx + cosf(an) * r), (int)(ebRy + sinf(an) * r * .8f), T->pri, a); }
  }
  for (auto& p : ebP) if (p.on) {
    p.t += dt; if (p.t >= p.life) { p.on = false; continue; }
    p.x += p.vx * dt; p.y += p.vy * dt; p.vy += 160 * dt; p.vx *= .96f;
    float a = 1 - p.t / p.life; bdCap(p.x, p.y, p.x - p.vx * .02f, p.y - p.vy * .02f, 1.2f, p.col);
    (void)a;
  }
}

// Settings > Demo: plays every scene in turn on the Builder face (and keeps the clock awake) until switched off.
void builderDemo(bool on) {
  bdDemo = on; bdDemoT = 0; bdDemoStep = 0;
  if (on) { if (S.face != 11) { bdDemoPrevFace = S.face; S.face = 11; } goPage(P_CLOCK, -1); }
  else { bdFake = false; bdWxMode = 0; bdScale = 1; if (bdDemoPrevFace != 11) S.face = (uint8_t)bdDemoPrevFace; bdDemoPrevFace = 11; }
}

// console: "bd rain|drizzle|storm|snow|clear|auto", "bd fire", "bd sit"
void bdDebug(const char* c, const char* c2) {
  if (!c) return;
  if (!strcmp(c, "time") && c2) { int h = 0, m = 0, sec = 0; if (!strcmp(c2, "off")) { bdFake = false; bdScale = 1; } else if (sscanf(c2, "%d:%d:%d", &h, &m, &sec) >= 2) bdTimeTo(h, m, sec); }
  else if (!strcmp(c, "slow") && c2) { bdScale = constrain(atof(c2), .05f, 4.f); if (!bdFake && bdScale != 1) { bdFake = true; bdFakeT = (double)time(nullptr); } }
  else if (!strcmp(c, "rush")) { bdWxMode = 1; bdTimeTo(19, 59, 47); }
  else if (!strcmp(c, "night")) bdTimeTo(23, 40, 51);
  else if (!strcmp(c, "demo")) builderDemo(!(c2 && !strcmp(c2, "off")));
  else if (!strcmp(c, "sky")) bdSkyEnable = !(c2 && !strcmp(c2, "off"));
  else if (!strcmp(c, "kite")) { bdUseC(0); bdClear(); bdWalk(frnd(15, 60), F_IDLE); bdPush(bdMk(A_KITE, F_IDLE, 12)); }
  else if (!strcmp(c, "plane")) { bdUseC(0); bdClear(); bdPush(bdMk(A_PLANE, F_IDLE)); }
  else if (!strcmp(c, "birds")) { for (auto& b : bdBirds) { b.st = B_AWAY; b.wait = frnd(0, 1.5f); } }
  else if (!strcmp(c, "confetti")) bdConfetti();
  if (!strcmp(c, "clear")) bdWxMode = 1; else if (!strcmp(c, "drizzle")) bdWxMode = 2; else if (!strcmp(c, "rain")) bdWxMode = 3;
  else if (!strcmp(c, "storm")) bdWxMode = 4; else if (!strcmp(c, "snow")) bdWxMode = 5; else if (!strcmp(c, "auto")) bdWxMode = 0;
  else if (!strcmp(c, "fire")) { bdUseC(0); bdClear(); bdWalk(BD_FETCH); bdPush(bdMk(A_FIRE)); }
  else if (!strcmp(c, "sit")) { bdUse(false); for (int d = 0; d < 4; d++) if (bdSlots[d * 7]) { bdClear(); BdAct a = bdMk(A_SIT, F_IDLE, 6); a.d = d; bdWalk(BD_DX[d] + BD_DW / 2.f, F_IDLE); bdPush(a); break; } }
  Serial.printf("builder: weather %d (mode %u)\n", bdWeather(), bdWxMode);
}
#undef bm
#undef bp
#undef bq
#undef bqn
#undef ba
#undef baOn
