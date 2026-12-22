#pragma once
/* ═══════════════════════════════════════════════════════════════════════════
   s_faces.h — 12 clock faces: Neon · Analog · Orbit · Retro · Rings · Words ·
   Matrix · Window · Sand · Life · Day · Builder (s_builder.h). All draw inside the 160×112 content viewport.
   ═══════════════════════════════════════════════════════════════════════════ */

// ─── shared "dock": weather · next alarm · live activity ───────────────────
void clockDock(const struct tm& t) {
  card(6, 74, 148, 34, 9, T->card);
  if (S.note[0]) {                                          // scrolling note from the web panel
    txt("NOTE", 12, 78, 1, T->acc);
    clipBegin(10, 88, 140, 18);
    int tw = spr.textWidth(S.note, 2);
    int x = 140 - (int)((millis() / 28) % (uint32_t)(tw + 140));
    txt(S.note, x, 0, 2, T->txt);
    clipEnd();
    return;
  }
  uint16_t dv = mixc(T->sub, T->card, 60);
  Wx w = wxCopy(); char b[24];
  // ── alarm column first: measure it, so the third column starts after it (nothing overlaps)
  uint8_t ai = 0; uint32_t n = nowS(), a = alarmNext(n, &ai);
  char at[12] = "OFF", asub[14] = ""; bool aoff = true;
  if (R.snoozeUntil) { strcpy(at, g_lang_fr ? "rappel" : "snooze"); fmtDur(asub, sizeof asub, R.snoozeUntil - n); aoff = false; }
  else if (a) {
    time_t ae = a; struct tm tt; localtime_r(&ae, &tt); fmtHM(at, sizeof at, tt.tm_hour, tt.tm_min, S.h24); aoff = false;
    uint32_t d = a - n;
    if (d >= 86400) snprintf(asub, sizeof asub, g_lang_fr ? "ds %luj" : "in %lud", (unsigned long)(d / 86400));
    else if (d >= 3600) snprintf(asub, sizeof asub, "%luh%02lum", (unsigned long)(d / 3600), (unsigned long)(d / 60 % 60));
    else snprintf(asub, sizeof asub, "%lu min", (unsigned long)(d / 60 + 1));
  }
  int aw = max(spr.textWidth(at, 2), spr.textWidth(asub, 1));
  int tc = max(104, 67 + aw + 7);                              // third column starts here
  spr.drawFastVLine(53, 80, 22, dv); spr.drawFastVLine(tc - 3, 80, 22, dv);
  if (w.valid) {
    drawWxIcon(wxIcon(w.code), 16, 90, .42f, w.day, T->card);
    snprintf(b, sizeof b, "%d", (int)lroundf(w.t)); degText(b, 28, 78, 2, T->txt, TL_DATUM);
    snprintf(b, sizeof b, "%d%%", w.hum); txt(b, 28, 96, 1, T->sub);
  } else {
    SunInfo si = sunToday();
    if (si.rise >= 0) { snprintf(b, sizeof b, "%d", (int)lroundf(si.elev)); degText(b, 12, 78, 2, T->txt, TL_DATUM); txt(g_lang_fr ? "sol" : "sun", 12, 96, 1, T->sub); }
    else txt("--", 28, 84, 2, T->sub);
  }
  iconBell(61, 87, aoff ? T->dim : T->acc);
  if (aoff) txt(at, 67, 84, 2, T->dim);
  else { txt(at, 67, 78, 2, T->txt); txt(asub, 67, 96, 1, T->sub); }
  const char* lab = g_lang_fr ? "BATTERIE" : "BATTERY";
  if (R.pomState == PS_RUN)      { lab = PH_TXT[R.pomPhase]; fmtDur(b, sizeof b, pomRemaining()); }
  else if (R.tmrState == TS_RUN) { lab = g_lang_fr ? "MINUTEUR" : "TIMER"; fmtDur(b, sizeof b, tmrRemaining()); }
  else if (R.swRun)              { lab = g_lang_fr ? "CHRONO" : "STOPW"; fmtDur(b, sizeof b, (int32_t)(swElapsed() / 1000)); }
  else if (R.hasBatt)            snprintf(b, sizeof b, "%u%%", battPct());
  else                           { lab = g_lang_fr ? "ALIM" : "POWER"; snprintf(b, sizeof b, "USB"); }
  int w3 = 154 - tc;
  clipBegin(tc, 76, w3, 30);
  txt(lab, w3 / 2, 4, 1, T->sub, TC_DATUM);
  txt(b, w3 / 2, 14, 2, T->txt, TC_DATUM);
  clipEnd();
}

// ─── NEON: anti-aliased 7-segment with per-segment fade & glow ─────────────
const uint8_t SEGMAP[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
const int8_t  SEGR[7][4] = {{6,0,14,6},{20,6,6,16},{20,28,6,16},{6,44,14,6},{0,28,6,16},{0,6,6,16},{6,22,14,6}};
float segLvl[4][7];
void segDigits(const int* xs, int y, const int* dig, uint16_t on, uint16_t ghost) {
  float a = min(1.f, fdt * 9.f);
  for (int d = 0; d < 4; d++) {
    uint8_t m = dig[d] < 0 ? 0 : SEGMAP[dig[d]];
    for (int s = 0; s < 7; s++) segLvl[d][s] += (((m >> s) & 1) - segLvl[d][s]) * a;
  }
  for (int d = 0; d < 4; d++) for (int s = 0; s < 7; s++) {
    float L = segLvl[d][s]; if (L < .05f) continue;
    const int8_t* r = SEGR[s];
    spr.fillSmoothRoundRect(xs[d] + r[0] - 2, y + r[1] - 2, r[2] + 4, r[3] + 4, 5, mixc(on, bgv(y + r[1]), (uint8_t)(L * 60)));
  }
  for (int d = 0; d < 4; d++) for (int s = 0; s < 7; s++) {
    const int8_t* r = SEGR[s];
    spr.fillSmoothRoundRect(xs[d] + r[0], y + r[1], r[2], r[3], 3, mixc(on, ghost, (uint8_t)(segLvl[d][s] * 255)));
  }
}
void faceNeon(const struct tm& t, float secF) {
  const int xs[4] = {16, 46, 88, 118};
  int hr = S.h24 ? t.tm_hour : (t.tm_hour % 12 == 0 ? 12 : t.tm_hour % 12);
  int dig[4] = {hr / 10, hr % 10, t.tm_min / 10, t.tm_min % 10};
  if (!S.h24 && dig[0] == 0) dig[0] = -1;
  if (!R.timeSynced) dig[0] = dig[1] = dig[2] = dig[3] = -1;
  segDigits(xs, 6, dig, T->pri, mixc(T->pri, bgv(30), 22));
  uint8_t ca = (uint8_t)(90 + 165 * (.5f + .5f * cosf((secF - floorf(secF)) * 6.2832f)));   // fraction only: keeps cosf's argument small (fast path)
  uint16_t cc = mixc(T->pri, bgv(30), ca);
  spr.fillSmoothCircle(80, 21, 3, cc); spr.fillSmoothCircle(80, 39, 3, cc);
  if (!S.h24 && R.timeSynced) txt(t.tm_hour < 12 ? "AM" : "PM", 147, 7, 1, T->sub);
  spr.fillSmoothRoundRect(16, 63, 128, 3, 1, mixc(T->pri, bgv(64), 40));
  float f = (t.tm_sec + (secF - floorf(secF))) / 60.f; int fw = (int)(128 * f);
  if (fw > 2) spr.fillSmoothRoundRect(16, 63, fw, 3, 1, mixc(T->acc, T->pri, (uint8_t)(f * 255)));
  spr.fillSmoothCircle(16 + fw, 64, 4, mixc(T->acc, bgv(64), 70));
  spr.fillSmoothCircle(16 + fw, 64, 2, COL_WHITE);
  if (!R.timeSynced) txt(g_lang_fr ? "synchro heure..." : "syncing time...", 80, 30, 2, T->sub, MC_DATUM);
  clockDock(t);
}

// ─── ANALOG: sweeping second hand, date window, weekday ────────────────────
void faceAnalog(const struct tm& t, float secF) {
  const int cx = 80, cy = 56, r = 52;
  spr.fillSmoothCircle(cx, cy, r + 2, mixc(T->pri, bgv(cy), 60));
  spr.fillSmoothCircle(cx, cy, r, T->card);
  for (int i = 0; i < 60; i++) {
    float a = i * 0.10472f, sa = sinf(a), ca = cosf(a);
    if (i % 5 == 0) wLine(cx + sa * (r - 4), cy - ca * (r - 4), cx + sa * (r - 10), cy - ca * (r - 10), i % 15 == 0 ? 3 : 2, i % 15 == 0 ? T->pri : T->txt, T->card);
    else spr.drawPixel(cx + sa * (r - 5), cy - ca * (r - 5), T->sub);
  }
  char b[8]; snprintf(b, sizeof b, "%d", t.tm_mday);
  card(cx + 18, cy - 7, 18, 14, 3, mixc(T->pri, T->card, 50)); txt(b, cx + 27, cy, 1, T->txt, MC_DATUM);
  txt(shortDay(t.tm_wday), cx, cy - 22, 1, T->sub, MC_DATUM);
  float s = t.tm_sec + (secF - floorf(secF));
  float ah = ((t.tm_hour % 12) + t.tm_min / 60.f) * .5236f, am = (t.tm_min + s / 60.f) * .10472f, as = s * .10472f;
  wLine(cx, cy, cx + sinf(ah) * 27, cy - cosf(ah) * 27, 5, T->txt, T->card);
  wLine(cx, cy, cx + sinf(am) * 40, cy - cosf(am) * 40, 3, T->pri, T->card);
  wLine(cx - sinf(as) * 10, cy + cosf(as) * 10, cx + sinf(as) * 46, cy - cosf(as) * 46, 1.5f, T->acc, T->card);
  spr.fillSmoothCircle(cx, cy, 4, T->acc, T->card); spr.fillSmoothCircle(cx, cy, 1, T->card, T->acc);
  Wx w = wxCopy();
  if (w.valid) { drawWxIcon(wxIcon(w.code), 13, 98, .38f, w.day, bgv(98)); snprintf(b, sizeof b, "%d", (int)lroundf(w.t)); degText(b, 4, 2, 2, T->txt, TL_DATUM); }
  if (alarmsOn()) iconBell(150, 8, T->acc);
  if (R.hasBatt) { snprintf(b, sizeof b, "%u%%", battPct()); txt(b, 156, 104, 1, T->sub, BR_DATUM); }
}

// ─── ORBIT: animated solar system (your v10 idea, rebuilt with AA) ──────────
float orbA[4] = {.3f, 1.9f, 3.4f, 5.1f};
void faceOrbit(const struct tm& t, float) {
  const int cx = 80, cy = 36;
  const int RX[4] = {22, 36, 52, 70}, RY[4] = {7, 11, 16, 22};
  const float SPD[4] = {1.1f, .7f, .42f, .26f};
  const uint16_t PC[4] = {C565(180,170,165), C565(232,196,96), C565(50,130,240), C565(214,84,50)};
  const uint8_t PR[4] = {2, 3, 4, 3};
  for (int i = 0; i < 4; i++) { spr.drawEllipse(cx, cy, RX[i], RY[i], mixc(T->pri, bgv(cy), 38)); orbA[i] = fmodf(orbA[i] + SPD[i] * fdt, 6.2832f); }
  auto planet = [&](int i) {
    float x = cx + RX[i] * cosf(orbA[i]), y = cy + RY[i] * sinf(orbA[i]);
    float lit = .55f + .45f * (.5f + .5f * sinf(orbA[i]));
    uint16_t c = mixc(PC[i], COL_BLACK, (uint8_t)(255 * lit)), bg = bgv((int)y);
    spr.fillSmoothCircle(x, y, PR[i] + 1, mixc(PC[i], bg, 50), bg);
    spr.fillSmoothCircle(x, y, PR[i], c, bg);
    if (i == 2) spr.drawPixel((int)x + 1, (int)y, C565(40, 160, 70));
    if (i == 3) spr.drawEllipse((int)x, (int)y, 6, 2, mixc(C565(230, 200, 140), bg, 150));
  };
  for (int i = 0; i < 4; i++) if (sinf(orbA[i]) < 0) planet(i);
  uint16_t b0 = bgv(cy); float pulse = .5f + .5f * sinf(wave(millis(), 600.f));
  spr.fillSmoothCircle(cx, cy, 13 + pulse * 2, mixc(C565(255,120,0), b0, 40), b0);
  spr.fillSmoothCircle(cx, cy, 10, C565(255,140,0), b0);
  spr.fillSmoothCircle(cx, cy, 7, C565(255,200,40), C565(255,140,0));
  spr.fillSmoothCircle(cx - 2, cy - 2, 3, C565(255,250,210), C565(255,200,40));
  for (int i = 0; i < 4; i++) if (sinf(orbA[i]) >= 0) planet(i);
  char b[8];
  if (R.timeSynced) fmtHM(b, sizeof b, t.tm_hour, t.tm_min, S.h24); else strcpy(b, "--:--");
  txtGlow(b, 80, 86, 6, T->txt, bgv(86));
  if (!S.h24 && R.timeSynced) txt(t.tm_hour < 12 ? "AM" : "PM", 156, 104, 1, T->sub, BR_DATUM);
  snprintf(b, sizeof b, ":%02d", t.tm_sec); txt(b, 4, 104, 1, T->sub, BL_DATUM);
}

// ─── RETRO: LCD with ghost segments ────────────────────────────────────────
void faceRetro(const struct tm& t, float) {
  uint16_t lcd = mixc(T->pri, COL_BLACK, 22);
  card(4, 4, 152, 64, 8, lcd);
  spr.drawRoundRect(4, 4, 152, 64, 8, mixc(T->pri, lcd, 70));
  char b[8];
  if (R.timeSynced) { int hr = S.h24 ? t.tm_hour : (t.tm_hour % 12 == 0 ? 12 : t.tm_hour % 12); snprintf(b, sizeof b, S.h24 ? "%02d:%02d" : "%d:%02d", hr, t.tm_min); }
  else strcpy(b, "--:--");
  txt("88:88", 148, 36, 7, mixc(T->pri, lcd, 30), MR_DATUM);
  txt(b, 148, 36, 7, T->pri, MR_DATUM);
  if (!S.h24 && R.timeSynced) txt(t.tm_hour < 12 ? "AM" : "PM", 10, 10, 1, T->pri);
  if (alarmsOn()) iconBell(14, 58, T->pri);
  char ds[20]; fmtShortDate(ds, sizeof ds, t);
  txt(ds, 6, 76, 2, T->txt);
  snprintf(b, sizeof b, "%02d", t.tm_sec); txt(b, 154, 72, 4, T->acc, TR_DATUM);
  Wx w = wxCopy(); char l[44];
  if (w.valid) snprintf(l, sizeof l, "%dC  %s  AQI %d", (int)lroundf(w.t), wxText(w.code), w.aqi);
  else { SunInfo si = sunToday(); if (si.rise >= 0) snprintf(l, sizeof l, g_lang_fr ? "LEV %02d:%02d  COUCH %02d:%02d" : "SUNRISE %02d:%02d  SUNSET %02d:%02d", si.rise / 60, si.rise % 60, si.set / 60, si.set % 60); else strcpy(l, g_lang_fr ? "attente synchro heure" : "waiting for time sync"); }
  txtFit(l, 6, 100, 1, T->sub, 148);
}

// ─── RINGS: hour / minute / second activity rings ──────────────────────────
void faceRings(const struct tm& t, float secF) {
  const int cx = 54, cy = 56; uint16_t b0 = bgv(cy);
  float s = t.tm_sec + (secF - floorf(secF));
  float fh = ((t.tm_hour % 12) + t.tm_min / 60.f) / 12.f, fm = (t.tm_min + s / 60.f) / 60.f, fs = s / 60.f;
  uint16_t c1 = T->pri, c2 = T->acc, c3 = nightNow ? T->sub : COL_OK;
  uint16_t k1 = mixc(c1, b0, 45), k2 = mixc(c2, b0, 45), k3 = mixc(c3, b0, 45);
  wArc(cx, cy, 51, 44, 0, 360, k1, b0, false); arcFrac(cx, cy, 51, 44, fh, c1, k1);
  wArc(cx, cy, 41, 35, 0, 360, k2, b0, false); arcFrac(cx, cy, 41, 35, fm, c2, k2);
  wArc(cx, cy, 32, 27, 0, 360, k3, b0, false); arcFrac(cx, cy, 32, 27, fs, c3, k3);
  char b[8];
  if (R.timeSynced) fmtHM(b, sizeof b, t.tm_hour, t.tm_min, S.h24); else strcpy(b, "--:--");
  txt(b, cx, cy - 3, 4, T->txt, MC_DATUM);
  snprintf(b, sizeof b, "%02d", t.tm_sec); txt(b, cx, cy + 15, 1, T->sub, MC_DATUM);
  txt(shortDay(t.tm_wday), 132, 14, 2, T->sub, MC_DATUM);
  snprintf(b, sizeof b, "%d", t.tm_mday); txt(b, 132, 38, 4, T->txt, MC_DATUM);
  txt(shortMon(t.tm_mon), 132, 56, 1, T->acc, MC_DATUM);
  Wx w = wxCopy();
  if (w.valid) { drawWxIcon(wxIcon(w.code), 132, 82, .42f, w.day, bgv(82)); snprintf(b, sizeof b, "%d", (int)lroundf(w.t)); degText(b, 132, 98, 2, T->txt, TC_DATUM); }
}

// ─── WORDS: classic letter-grid word clock (French QlockTwo + English) ──────
const char* const WGRID_EN[10] = {"ITLISASAMPM", "ACQUARTERDC", "TWENTYFIVEX", "HALFSTENFTO", "PASTERUNINE",
                                  "ONESIXTHREE", "FOURFIVETWO", "EIGHTELEVEN", "SEVENTWELVE", "TENSEOCLOCK"};
const char* const WGRID_FR[10] = {"ILNESTODEUX", "QUATRETROIS", "NEUFUNESEPT", "HUITSIXCINQ", "MIDIXMINUIT",
                                  "ONZERHEURES", "MOINSOLEDIX", "ETRQUARTPMD", "VINGT-CINQU", "ETSDEMIEPAM"};
struct WW { uint8_t r, c, n; };
enum { W_IT, W_IS, W_A, W_QUARTER, W_TWENTY, W_FIVEM, W_HALF, W_TENM, W_TO, W_PAST, W_OCLOCK, W_H0 };
const WW WORDS_EN[] = {{0,0,2},{0,3,2},{1,0,1},{1,2,7},{2,0,6},{2,6,4},{3,0,4},{3,5,3},{3,9,2},{4,0,4},{9,5,6},
  /* hours 12,1..11 */ {8,5,6},{5,0,3},{6,8,3},{5,6,5},{6,0,4},{6,4,4},{5,3,3},{8,0,5},{7,0,5},{4,7,4},{9,0,3},{7,5,6}};
enum { F_IL, F_EST, F_HEURE, F_HEURES, F_MOINS, F_LE, F_DIXM, F_ET1, F_QUART, F_VINGT, F_VINGTCINQ, F_CINQM, F_ET2, F_DEMIE, F_MINUIT, F_MIDI, F_H1 };
const WW WORDS_FR[] = {
  {0,0,2},{0,3,3},{5,5,5},{5,5,6},{6,0,5},{6,6,2},{6,8,3},{7,0,2},{7,3,5},{8,0,5},{8,0,10},{8,6,4},{9,0,2},{9,3,5},{4,5,6},{4,0,4},
  /* 1..11 */ {2,4,3},{0,7,4},{1,6,5},{1,0,6},{3,7,4},{3,4,3},{2,7,4},{3,0,4},{2,0,4},{4,2,3},{5,0,4}
};
uint8_t wordLit[11][12]; float wordLvl[10][11];
void faceWords(const struct tm& t, float) {
  memset(wordLit, 0, sizeof wordLit);
  const char* const* grid = g_lang_fr ? WGRID_FR : WGRID_EN;
  int m5 = t.tm_min / 5;
  if (g_lang_fr) {
    auto on = [&](int w) { const WW& x = WORDS_FR[w]; for (int i = 0; i < x.n; i++) wordLit[x.r][x.c + i] = 1; };
    on(F_IL); on(F_EST);
    int h24 = t.tm_hour;
    if (m5 >= 7) h24 = (h24 + 1) % 24;
    if (R.timeSynced) {
      if (h24 == 0) on(F_MINUIT);
      else if (h24 == 12) on(F_MIDI);
      else {
        int h12 = h24 % 12;
        on(F_H1 + (h12 - 1));
        on(h12 == 1 ? F_HEURE : F_HEURES);
      }
      switch (m5) {
        case 0: break;
        case 1: on(F_CINQM); break;
        case 2: on(F_DIXM); break;
        case 3: on(F_ET1); on(F_QUART); break;
        case 4: on(F_VINGT); break;
        case 5: on(F_VINGTCINQ); break;
        case 6: on(F_ET2); on(F_DEMIE); break;
        case 7: on(F_MOINS); on(F_VINGTCINQ); break;
        case 8: on(F_MOINS); on(F_VINGT); break;
        case 9: on(F_MOINS); on(F_LE); on(F_QUART); break;
        case 10: on(F_MOINS); on(F_DIXM); break;
        default: on(F_MOINS); on(F_CINQM); break;
      }
    }
  } else {
    auto on = [&](int w) { const WW& x = WORDS_EN[w]; for (int i = 0; i < x.n; i++) wordLit[x.r][x.c + i] = 1; };
    int h = t.tm_hour % 12;
    on(W_IT); on(W_IS);
    switch (m5) {
      case 0: on(W_OCLOCK); break;
      case 1: on(W_FIVEM); on(W_PAST); break;      case 2: on(W_TENM); on(W_PAST); break;
      case 3: on(W_A); on(W_QUARTER); on(W_PAST); break;
      case 4: on(W_TWENTY); on(W_PAST); break;     case 5: on(W_TWENTY); on(W_FIVEM); on(W_PAST); break;
      case 6: on(W_HALF); on(W_PAST); break;       case 7: on(W_TWENTY); on(W_FIVEM); on(W_TO); break;
      case 8: on(W_TWENTY); on(W_TO); break;       case 9: on(W_A); on(W_QUARTER); on(W_TO); break;
      case 10: on(W_TENM); on(W_TO); break;        default: on(W_FIVEM); on(W_TO); break;
    }
    if (m5 >= 7) h = (h + 1) % 12;
    if (R.timeSynced) on(W_H0 + h);
  }
  float a = min(1.f, fdt * 5);
  const int x0 = 3, y0 = 2, cw = 14, chh = 10;
  for (int r = 0; r < 10; r++) for (int c = 0; c < 11; c++) {
    wordLvl[r][c] += (wordLit[r][c] - wordLvl[r][c]) * a;
    float L = wordLvl[r][c]; char s[2] = {grid[r][c], 0};
    int x = x0 + c * cw + cw / 2, y = y0 + r * chh + chh / 2;
    if (L > .1f) spr.fillSmoothCircle(x, y, 5, mixc(T->pri, bgv(y), (uint8_t)(L * 40)));
    txt(s, x, y, 1, mixc(T->pri, mixc(T->dim, bgv(y), 120), (uint8_t)(L * 255)), MC_DATUM);
  }
  for (int i = 0; i < 4; i++) {
    int x = 62 + i * 12; bool lit = i < t.tm_min % 5;
    if (lit) spr.fillSmoothCircle(x, 106, 2.5f, T->acc); else spr.drawCircle(x, 106, 2, T->dim);
  }
}

// ─── MATRIX: digital rain with the time punched through it ─────────────────
struct Drop { float y, v; uint8_t len; };
Drop drops[20]; bool dropsInit = false;
void faceMatrix(const struct tm& t, float) {
  uint16_t g = nightNow ? T->pri : C565(40, 255, 110), bg = COL_BLACK;
  spr.fillRect(0, 0, W, CH, bg);
  if (!dropsInit) { for (auto& d : drops) { d.y = random(-80, 112); d.v = 25 + random(70); d.len = 4 + random(8); } dropsInit = true; }
  uint32_t tk = millis() / 120;
  for (int c = 0; c < 20; c++) {
    Drop& d = drops[c]; d.y += d.v * fdt;
    if (d.y - d.len * 9 > CH) { d.y = -random(10, 60); d.v = 25 + random(70); d.len = 4 + random(8); }
    for (int k = 0; k < d.len; k++) {
      int y = (int)d.y - k * 9; if (y < -8 || y > CH) continue;
      uint32_t hsh = (c * 131 + (y / 9) * 71 + (tk + c * 7) / (k ? 3 : 1)) * 2654435761u;
      char s[2] = {(char)(33 + (hsh >> 24) % 90), 0};
      uint16_t col = k == 0 ? mixc(COL_WHITE, g, 160) : mixc(g, bg, (uint8_t)(230 - k * 220 / d.len));
      txt(s, c * 8 + 1, y, 1, col);
    }
  }
  char b[8];
  if (R.timeSynced) fmtHM(b, sizeof b, t.tm_hour, t.tm_min, S.h24); else strcpy(b, "--:--");
  int tw = spr.textWidth(b, 6);
  spr.fillSmoothRoundRect(80 - tw / 2 - 8, 30, tw + 16, 52, 8, mixc(g, bg, 18));
  spr.drawRoundRect(80 - tw / 2 - 8, 30, tw + 16, 52, 8, mixc(g, bg, 120));
  txtGlow(b, 80, 56, 6, g, bg);
  char ds[16]; fmtShortDate(ds, sizeof ds, t);
  txt(ds, 80, 94, 1, mixc(g, bg, 200), MC_DATUM);
}

// Blend straight into the frame buffer (content coords). The sprite stores pixels byte-swapped.
// Packed RGB565 blend: spreads the 3 channels into one 32-bit word so a single multiply blends all of them.
static inline uint16_t blend565(uint16_t fg, uint16_t bg, uint8_t a) {
  uint32_t f = (fg | ((uint32_t)fg << 16)) & 0x07E0F81Fu, b = (bg | ((uint32_t)bg << 16)) & 0x07E0F81Fu;
  uint32_t r = ((((f - b) * (uint32_t)(a >> 3)) >> 5) + b) & 0x07E0F81Fu;
  return (uint16_t)(r | (r >> 16));
}
uint16_t* fbP = nullptr;                                     // frame buffer, set at the start of a face that blends
static inline void fbBlend(int x, int y, uint16_t c, uint8_t a) {
  int ax = x + curDX;
  if (!fbP || ax < 0 || ax >= W || ax < curDX || ax >= curDX + W || y < 0 || y >= CH || a < 8) return;
  uint16_t* p = fbP + (y + SB) * W + ax;
  uint16_t v = (uint16_t)((*p >> 8) | (*p << 8));
  v = blend565(c, v, a);
  *p = (uint16_t)((v >> 8) | (v << 8));
}
// Soft radial glow in integer maths (the C3 has no FPU: a float per pixel cost ~12 ms a frame)
void glow(int cx, int cy, int R, uint16_t col, int strength) {
  if (strength <= 0) return;
  int R2 = R * R;
  for (int dy = -R; dy <= R; dy++) {
    int y = cy + dy; if (y < 0 || y >= CH) continue;
    for (int dx = -R; dx <= R; dx++) {
      int d2 = dx * dx + dy * dy; if (d2 >= R2) continue;
      int q = ((R2 - d2) << 8) / R2;                      // 0..256
      int a = (strength * ((q * q) >> 8)) >> 8;
      if (a > 0) fbBlend(cx + dx, y, col, (uint8_t)min(a, 255));
    }
  }
}
static uint16_t rgbMix(const uint8_t* a, const uint8_t* b, float f, float grey) {
  float c[3];
  for (int i = 0; i < 3; i++) c[i] = a[i] + (b[i] - a[i]) * f;
  float l = .3f * c[0] + .59f * c[1] + .11f * c[2];
  for (int i = 0; i < 3; i++) c[i] += (l * .8f - c[i]) * grey;      // overcast: wash toward grey
  return C565((uint8_t)constrain(c[0], 0.f, 255.f), (uint8_t)constrain(c[1], 0.f, 255.f), (uint8_t)constrain(c[2], 0.f, 255.f));
}

// ─── WINDOW: the real sky outside, live ────────────────────────────────────
// Sun at its real position and height for your city, sky colour from the sun's elevation, clouds / rain / snow / fog / storm
// from the current weather, cloud speed from the real wind, moon with the right phase, city lights that switch on at dusk.
struct SkyKey { int8_t e; uint8_t t[3], h[3]; };
const SkyKey SKYK[] = {
  {-18, {6, 10, 34},   {58, 40, 72}},            // night: lifted above the panel's black level, city glow on the horizon
  {-10, {10, 16, 52},  {70, 46, 92}},
  {-4,  {22, 30, 86},  {176, 88, 96}},
  {0,   {44, 62, 130}, {255, 128, 66}},
  {5,   {60, 112, 196},{255, 186, 122}},
  {14,  {44, 124, 222},{160, 206, 242}},
  {40,  {26, 108, 234},{138, 196, 250}},
};
void skyCols(float e, float grey, uint16_t& top, uint16_t& hor) {
  const int n = sizeof SKYK / sizeof SKYK[0];
  int i = 0; while (i < n - 2 && e > SKYK[i + 1].e) i++;
  float f = constrain((e - SKYK[i].e) / (float)(SKYK[i + 1].e - SKYK[i].e), 0.f, 1.f);
  top = rgbMix(SKYK[i].t, SKYK[i + 1].t, f, grey);
  hor = rgbMix(SKYK[i].h, SKYK[i + 1].h, f, grey);
}
struct Cl { float x; int8_t y; float s; };
Cl clouds[6]; bool cloudsInit = false;
struct Fx { float x, y, v; };
Fx wxP[40]; bool wxPInit = false;
uint32_t boltAt = 0, boltNext = 0, meteorAt = 0, meteorNext = 0, birdsAt = 0;
static inline uint32_t hsh(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16; return x; }

uint32_t wProf[7], wProfN = 0, wpT = 0;                 // console "prof": time per section of the Window face
#define WP(i) do { uint32_t _n = micros(); wProf[i] += _n - wpT; wpT = _n; } while (0)
float dbgElev = NAN; int8_t dbgWx = -1;                    // console "sky <elev|off> [weather 0-7]" for testing
// Solar elevation (degrees) at any local hour of a given day (same NOAA formula as sunToday())
float solarElevAt(float hLocal, int yday) {
  float hr = hLocal - localOffsetS() / 3600.f;
  float g = 2 * PI / 365 * (yday + (hr - 12) / 24);
  float eqt = 229.18f * (0.000075f + 0.001868f * cosf(g) - 0.032077f * sinf(g) - 0.014615f * cosf(2 * g) - 0.040849f * sinf(2 * g));
  float decl = 0.006918f - 0.399912f * cosf(g) + 0.070257f * sinf(g) - 0.006758f * cosf(2 * g) + 0.000907f * sinf(2 * g);
  float ha = ((hr * 60 + eqt + 4 * S.lon) / 4 - 180) * DEG2RAD, la = S.lat * DEG2RAD;
  return asinf(sinf(la) * sinf(decl) + cosf(la) * cosf(decl) * cosf(ha)) * RAD2DEG;
}
// Timelapse (tap the Window face): the next 24 hours race past in 12 s with the real sun path and the forecast rain
#define TL_MS 12000
uint32_t tlAt = 0;
bool timelapseOn() { return tlAt && millis() - tlAt < TL_MS; }
void faceWindow(const struct tm& t0, float secF) {
  struct tm t = t0; float tlP = -1; int8_t tlRain = -1;
  if (timelapseOn()) {
    tlP = (millis() - tlAt) / (float)TL_MS;
    float e = tlP < .5f ? 2 * tlP * tlP : 1 - 2 * (1 - tlP) * (1 - tlP);   // ease in and out: lingers on "now" at both ends
    int m = (t0.tm_hour * 60 + t0.tm_min + (int)(e * 1440)) % 1440;
    t.tm_hour = m / 60; t.tm_min = m % 60; t.tm_sec = 0;
    Wx wf = wxCopy(); int idx = (t.tm_hour - wf.h0 + 24) % 24;
    if (wf.valid && idx < 12) tlRain = wf.hP[idx];                    // forecast rain chance for that hour
  }
  const int GY = 101;                                   // street level (content y)
  wpT = micros();
  fbP = (uint16_t*)spr.getPointer();
  Wx w = wxCopy(); SunInfo si = sunToday();
  WxIcon k = dbgWx >= 0 ? (WxIcon)dbgWx : w.valid ? wxIcon(w.code) : WI_SUN;
  if (!isnan(dbgElev)) si.elev = dbgElev;
  if (tlP >= 0) {                                                       // timelapse: sun height for the simulated hour, rain from the forecast
    si.elev = solarElevAt(t.tm_hour + t.tm_min / 60.f, t.tm_yday);
    if (tlRain >= 60) k = WI_RAIN; else if (tlRain >= 35) k = WI_DRIZZLE; else if (tlRain >= 0 && (k == WI_RAIN || k == WI_DRIZZLE || k == WI_STORM)) k = WI_PARTLY;
  }
  float cover = k == WI_SUN ? 0 : k == WI_PARTLY ? .2f : k == WI_FOG ? .55f : k == WI_DRIZZLE ? .6f : k == WI_SNOW ? .6f : k == WI_STORM ? .9f : .75f;
  bool realCloud = dbgWx < 0 && w.valid && (k == WI_SUN || k == WI_PARTLY || k == WI_CLOUD);   // dry weather: use the measured cloud %
  if (realCloud) cover = w.cloud * .0075f;
  float elev = R.timeSynced ? si.elev : 30;
  float dark = constrain((-elev - 1) / 10.f, 0.f, 1.f);            // 0 day .. 1 night
  float lowSun = constrain(1 - fabsf(elev - 2) / 12.f, 0.f, 1.f);  // golden hour weight
  uint16_t top, hor; skyCols(elev, cover, top, hor);
  uint32_t ms = millis();
  bool flash = false;
  if (k == WI_STORM) {
    if (!boltNext || ms > boltNext) { boltAt = ms; boltNext = ms + 2500 + random(5000); if (S.leds && !nightNow) ledFlash(255, 220, 0); if (!nightNow) sa_play(SA_THUNDER); }   // the LED flashes with the lightning
    flash = ms - boltAt < 110;
  }
  for (int y = 0; y < CH; y++) {                          // sky gradient
    float f = (float)y / (CH - 1); f = f * f;
    uint16_t c = mixc(hor, top, (uint8_t)(f * 255));
    if (flash) c = mixc(C565(220, 225, 255), c, 120);
    spr.drawFastHLine(0, y, W, c);
  }
  auto skyAt = [&](int y) -> uint16_t { float f = constrain((float)y / (CH - 1), 0.f, 1.f); f = f * f; return mixc(hor, top, (uint8_t)(f * 255)); };

  WP(0);
  // stars
  float starA = dark * (1 - cover);
  if (starA > .05f) for (int i = 0; i < 40; i++) {
    uint32_t h = hsh(i * 7919 + 13);
    int sx = h % W, sy = (h >> 8) % (GY - 30);
    float tw = .55f + .45f * sinf(wave(ms, 300.f + (h >> 20) % 400) + i);
    spr.drawPixel(sx, sy, mixc(COL_WHITE, skyAt(sy), (uint8_t)(starA * tw * ((h >> 16) % 2 ? 230 : 140))));
  }

  int nowM = t.tm_hour * 60 + t.tm_min;
  // night extras: shooting stars (now and then, or on a tap) and a plane with blinking lights
  if (starA > .3f) {
    if (!meteorNext) meteorNext = ms + 20000 + random(40000);
    if (ms > meteorNext) { meteorAt = ms; meteorNext = ms + 25000 + random(50000); }
    uint32_t me = ms - meteorAt;
    if (meteorAt && me < 650) {
      float f = me / 650.f, x0 = 30 + (meteorAt / 13) % 90, y0 = 6 + (meteorAt / 7) % 20;
      float hx = x0 + f * 60, hy = y0 + f * 26;
      for (int k = 0; k < 10; k++) { float tx = hx - k * 2.3f, ty = hy - k * 1.0f; spr.drawPixel((int)tx, (int)ty, mixc(COL_WHITE, skyAt((int)ty), (uint8_t)((255 - k * 24) * (1 - f * .6f)))); }
    }
    uint32_t pc = ms % 90000;                            // a plane every 90 s, 30 s across
    if (pc < 30000) {
      float px = W + 6 - pc * (W + 12) / 30000.f; int py = 22 + (int)((ms / 90000) % 3) * 6;
      spr.drawFastHLine((int)px - 1, py, 3, mixc(C565(120, 120, 140), skyAt(py), 160));
      if ((ms / 450) % 2) spr.drawPixel((int)px - 2, py, C565(255, 50, 50));
      if ((ms / 450 + 1) % 3 == 0) spr.drawPixel((int)px + 2, py, COL_WHITE);
    }
  }
  WP(1);
  // sun: x from the day fraction, height from the real elevation
  if (si.rise >= 0 && si.set >= 0 && elev > -6) {
    float dayLen = (float)((si.set - si.rise + 1440) % 1440);
    float f = ((nowM - si.rise + 1440) % 1440 + t.tm_sec / 60.f) / max(1.f, dayLen);
    if (f > 1.2f) f -= 1440.f / max(1.f, dayLen);
    float decl = 23.44f * sinf(2 * PI * (284 + t.tm_yday + 1) / 365.f);
    float noon = max(25.f, 90 - fabsf(S.lat - decl));
    int sx = 8 + (int)(constrain(f, -.05f, 1.05f) * 144), sy = GY - 2 - (int)(elev * (GY - 14) / noon);
    uint16_t sc = mixc(C565(255, 120, 50), C565(255, 240, 190), (uint8_t)(lowSun * 255));
    if (cover < .7f) glow(sx, sy, 18 + (int)(lowSun * 16), sc, (int)((110 + lowSun * 90) * (1 - cover)));   // stronger and warmer near the horizon
    if (cover < .85f) spr.fillSmoothCircle(sx, sy, 5, mixc(sc, skyAt(sy), (uint8_t)(255 * (1 - cover * .8f))), skyAt(sy));
  }
  WP(2);
  // moon through the night (phase is real, the path is a simple arc)
  if (dark > .2f && cover < .7f && si.rise >= 0 && si.set >= 0) {
    float nl = (float)((si.rise - si.set + 1440) % 1440);
    float f = ((nowM - si.set + 1440) % 1440) / max(1.f, nl);
    if (f <= 1) {
      int mx = 10 + (int)(f * 140), my = 44 - (int)(sinf(f * PI) * 32);
      uint16_t mb = skyAt(my);
      float il = moonIllum(moonPhase());
      glow(mx, my, 20, C565(170, 190, 240), (int)((30 + 70 * il) * (1 - cover)));
      drawMoon(mx, my, 7, moonPhase(), skyAt(my));
    }
  }
  WP(3);
  // birds on a clear day
  if ((elev > 6 && cover < .5f) || (birdsAt && ms - birdsAt < 12000)) {
    uint32_t cyc = (birdsAt && ms - birdsAt < 12000) ? ms - birdsAt : ms % 38000; if (cyc < 12000) {
      float bx = -20 + cyc * 200.f / 12000;
      for (int b = 0; b < 3; b++) {
        float x = bx - b * 9, y = 40 + b * 4 + sinf(wave(ms, 900.f) + b) * 3; int fl = ((ms / 140) + b) % 2 ? 2 : -1;
        uint16_t bc = mixc(C565(30, 34, 50), skyAt((int)y), 200);
        spr.drawLine(x - 3, y + fl, x, y, bc); spr.drawLine(x, y, x + 3, y + fl, bc);
      }
    }
  }
  // clouds drift with the real wind
  int nC = realCloud ? (w.cloud + 10) / 20 : k == WI_SUN ? 0 : k == WI_PARTLY ? 2 : k == WI_FOG ? 3 : 5;   // 0..5 clouds
  if (!cloudsInit) { for (int i = 0; i < 6; i++) clouds[i] = {(float)(i * 37 % W), (int8_t)(8 + (i * 17) % 44), .55f + (i % 3) * .18f}; cloudsInit = true; }
  float wind = w.valid ? w.wind : 8;
  uint16_t cDay = cover > .7f ? C565(150, 156, 172) : C565(244, 246, 252), cNight = C565(46, 52, 78);
  uint16_t cc = mixc(cNight, cDay, (uint8_t)(dark * 255));
  cc = mixc(mixc(C565(255, 150, 110), cc, 140), cc, (uint8_t)(lowSun * 255 * (1 - cover)));
  for (int i = 0; i < nC; i++) {
    Cl& c = clouds[i]; c.x += (1.2f + wind * .22f) * c.s * fdt * (tlP >= 0 ? 30 : 1); if (c.x > W + 30) c.x = -34;
    uint16_t bg = skyAt(c.y); cloudShape(c.x, c.y, c.s, mixc(cc, bg, 230), bg);
  }
  // rain / snow
  bool rain = k == WI_RAIN || k == WI_DRIZZLE || k == WI_STORM, snow = k == WI_SNOW;
  if (rain || snow) {
    if (!wxPInit) { for (auto& p : wxP) { p.x = random(W); p.y = random(GY); p.v = .7f + random(60) / 100.f; } wxPInit = true; }
    int nP = k == WI_DRIZZLE ? 18 : 40; float slant = wind * .5f;
    for (int i = 0; i < nP; i++) {
      Fx& p = wxP[i];
      if (rain) { p.y += 150 * p.v * fdt; p.x += slant * fdt; } else { p.y += 18 * p.v * fdt; p.x += sinf(wave(ms, 700.f) + i) * 8 * fdt + slant * .3f * fdt; }
      if (p.y > GY + 6) { p.y = -random(20); p.x = random(-20, W); }
      if (p.x > W) p.x -= W + 20;
      if (rain) spr.drawLine(p.x, p.y, p.x - slant * .03f, p.y - 4, mixc(C565(170, 190, 230), skyAt((int)p.y), 150));
      else spr.fillSmoothCircle(p.x, p.y, p.v > 1 ? 1.4f : .9f, COL_WHITE, skyAt((int)p.y));
    }
  }
  if (flash) {                                             // the bolt
    int x = 30 + (boltAt / 7) % 100, y = 0;
    while (y < GY - 20) { int nx = x + (int)((hsh(boltAt + y) % 13) - 6), ny = y + 8; spr.drawLine(x, y, nx, ny, COL_WHITE); spr.drawLine(x + 1, y, nx + 1, ny, C565(200, 210, 255)); x = nx; y = ny; }
  }
  if (k == WI_FOG) for (int b = 0; b < 3; b++) {           // drifting fog bands
    int yb = 54 + b * 16; float o = sinf(wave(ms, 2500.f) + b) * 20;
    uint8_t wav[W / 4]; for (int s = 0; s < W / 4; s++) wav[s] = (uint8_t)(150 + 100 * sinf((s * 4 + o) / 13.f));   // 4 px segments
    for (int y = yb - 5; y < yb + 5; y++) { int rowA = 90 * (5 - abs(y - yb)) / 5; uint16_t sk = skyAt(y);
      for (int s = 0; s < W / 4; s++) spr.drawFastHLine(s * 4, y, 4, blend565(C565(200, 205, 215), sk, (uint8_t)((rowA * wav[s]) >> 8))); }
  }
  WP(4);
  // the city: far layer in haze, near layer with windows that light up at dusk
  // Day: neutral grey haze (the panel turns any blue-tinted dark into plain blue and the skyline vanished). Night: dark, horizon-tinted.
  uint16_t farDay = blend565(C565(150, 148, 156), hor, 150), nearDay = C565(56, 52, 58);
  uint16_t farNight = mixc(COL_BLACK, hor, 160), nearNight = mixc(COL_BLACK, hor, 245);
  uint16_t far = mixc(farNight, farDay, (uint8_t)(dark * 255)), nearC = mixc(nearNight, nearDay, (uint8_t)(dark * 255));
  for (int x = 0, i = 0; x < W; i++) { uint32_t h = hsh(i * 31 + 7); int bw = 8 + h % 12, bh = 12 + (h >> 8) % 22; spr.fillRect(x, GY - bh, bw, CH - (GY - bh), far); x += bw; }
  float lights = constrain((-elev + 4) / 8.f, 0.f, 1.f);
  for (int x = -4, i = 0; x < W; i++) {
    uint32_t h = hsh(i * 97 + 3); int bw = 10 + h % 14, bh = 6 + (h >> 8) % 18, top = GY + 8 - bh;
    spr.fillRect(x, top, bw, CH - top, nearC);
    for (int wy = top + 3; wy < GY - 1; wy += 4) for (int wx = x + 2; wx < x + bw - 2; wx += 3) {
      uint32_t q = hsh((wx * 131) ^ (wy * 7) ^ i);
      if (lights > 0 && (q % 1000) < lights * 520) { uint16_t lc = (q >> 12) % 5 ? C565(255, 196, 110) : C565(190, 220, 255); spr.drawFastHLine(wx, wy, 2, mixc(lc, nearC, (uint8_t)(120 + 135 * lights))); }
      else if (dark < .3f && (q >> 10) % 3 == 0) spr.drawFastHLine(wx, wy, 2, mixc(top, nearC, 50));
    }
    if (i == 3) { spr.drawFastVLine(x + bw / 2, top - 8, 8, nearC); if (dark > .3f && (ms / 700) % 2) spr.fillSmoothCircle(x + bw / 2, top - 8, 1.2f, C565(255, 40, 40), skyAt(top - 8)); }
    x += bw;
  }
  WP(5);
  // time + a quiet line of info
  char b[16];
  if (R.timeSynced) fmtHM(b, sizeof b, t.tm_hour, t.tm_min, S.h24); else strcpy(b, "--:--");
  const int TY = 46;                                      // centred in the open sky, clear of the skyline
  uint16_t sh = mixc(COL_BLACK, skyAt(TY), 150);
  txt(b, 82, TY + 2, 6, sh, MC_DATUM); txt(b, 80, TY, 6, COL_WHITE, MC_DATUM);
  if (!S.h24 && R.timeSynced) txt(t.tm_hour < 12 ? "AM" : "PM", 156, TY - 22, 1, mixc(COL_WHITE, skyAt(TY - 22), 200), TR_DATUM);
  spr.fillRect(0, GY, W, CH - GY, mixc(COL_BLACK, nearC, 80));     // the street: weather lives here, out of the sky's way
  spr.drawFastHLine(0, GY, W, mixc(hor, nearC, 40));
  if (tlP >= 0) {                                                       // timelapse: progress along the street
    spr.drawFastHLine(0, GY, (int)(W * tlP), T->acc);
    txt(tlRain >= 35 ? (g_lang_fr ? "24H SUIV. - PLUIE PREVUE" : "NEXT 24 H  -  RAIN EXPECTED")
                     : (g_lang_fr ? "24 HEURES SUIVANTES" : "NEXT 24 HOURS"), 80, GY + 5, 1, mixc(C565(255, 220, 170), nearC, 200), MC_DATUM);
  } else if (w.valid) {
    char ds[40]; snprintf(ds, sizeof ds, "%dC  %s", (int)lroundf(w.t), wxText(w.code)); upcase(ds);
    txt(ds, 80, GY + 5, 1, mixc(C565(255, 220, 170), nearC, 200), MC_DATUM);
  }
  WP(6); wProfN++;
}

// ─── SAND: every minute the changed digits collapse and new sand pours in ──
// Grains fill each digit from the bottom up, loose grains pile into a dune that settles and slowly sinks,
// and a thin stream walks across under the digits to show the seconds.
#define SG_N 1400
#define SG_Y0 4                                            // digit area top (content y), 2 px cells
struct Grain { float x, y, vx, vy; uint8_t tx, ty, st, c, hold; };   // st 0 free, 1 pouring, 2 settled, 3 loose (after `hold` frames)
Grain* sg = nullptr; uint16_t* sgOwn = nullptr; float dune[W];
uint16_t sgQ[1200]; int sgQn = 0, sgQi = 0, sgFree = 0; char sgKey[8] = "";
void sandMask(const char* s, uint8_t* m) {                 // 80 x 28 cells
  TFT_eSprite ms(&tft); ms.setColorDepth(1);
  memset(m, 0, 80 * 28);
  if (!ms.createSprite(160, 56)) return;
  ms.fillSprite(0); ms.setTextColor(1); ms.setTextFont(7);
  const char* c = strchr(s, ':');                          // hours right of the colon gap, minutes left of it; the colon itself is drawn as dots
  char hh[4] = ""; if (c && c - s < 4) { memcpy(hh, s, c - s); hh[c - s] = 0; }
  const char* mm = c ? c + 1 : s;                          // centre "h:mm" or "hh:mm" as a whole
  int wh = ms.textWidth(hh), wm = ms.textWidth(mm), x0 = 80 - (wh + 16 + wm) / 2;
  ms.setTextDatum(ML_DATUM); ms.drawString(hh, x0, 28); ms.drawString(mm, x0 + wh + 16, 28);
  for (int y = 0; y < 28; y++) for (int x = 0; x < 80; x++) m[y * 80 + x] = ms.readPixel(x * 2 + 1, y * 2 + 1) ? 1 : 0;
  int cc = (x0 + wh + 8) / 2;
  if (c) for (int y : {8, 9, 18, 19}) for (int x : {cc - 1, cc}) if (x >= 0 && x < 80) m[y * 80 + x] = 1;
  ms.deleteSprite();
}
int sgAlloc() { for (int n = 0; n < SG_N; n++) { int i = (sgFree + n) % SG_N; if (!sg[i].st) { sgFree = (i + 1) % SG_N; return i; } } return -1; }
void sandRebuild(const char* key) {
  static uint8_t m[80 * 28];
  sandMask(key, m);
  for (int i = 0; i < SG_N; i++) {                         // grains that are no longer needed let go
    Grain& g = sg[i];
    if ((g.st == 1 || g.st == 2) && !m[g.ty * 80 + g.tx]) {   // crumble: lower grains go first, with a little randomness
      g.st = 3; g.vx = random(-18, 19); g.vy = -random(0, 25); g.hold = (uint8_t)min(70, (27 - g.ty) * 2 + (int)random(0, 14));
      sgOwn[g.ty * 80 + g.tx] = 0;
    }
  }
  sgQn = sgQi = 0;                                         // empty cells, bottom row first, shuffled inside a row
  for (int y = 27; y >= 0; y--) {
    int s0 = sgQn;
    for (int x = 0; x < 80; x++) if (m[y * 80 + x] && !sgOwn[y * 80 + x] && sgQn < 1200) sgQ[sgQn++] = y * 80 + x;
    for (int i = sgQn - 1; i > s0; i--) { int j = s0 + random(i - s0 + 1); uint16_t tq = sgQ[i]; sgQ[i] = sgQ[j]; sgQ[j] = tq; }
  }
}
void faceSand(const struct tm& t, float secF) {
  if (!sg) {
    sg = (Grain*)calloc(SG_N, sizeof(Grain)); sgOwn = (uint16_t*)calloc(80 * 28, sizeof(uint16_t));
    if (!sg || !sgOwn) { free(sg); free(sgOwn); sg = nullptr; sgOwn = nullptr; faceNeon(t, secF); return; }
    for (int x = 0; x < W; x++) dune[x] = 3;
  }
  char key[8];
  if (R.timeSynced) fmtHM(key, sizeof key, t.tm_hour, t.tm_min, S.h24); else strcpy(key, "--:--");
  if (strcmp(key, sgKey)) { if (sgKey[0]) sa_play(SA_SAND); strcpy(sgKey, key); sandRebuild(key); }
  const float G = 320;
  // pour: a handful of grains per frame, more when a lot is missing
  int spawn = 7;                                          // ~2 s for a full face: slow enough to watch it pour
  for (int s = 0; s < spawn && sgQi < sgQn; s++) {
    uint16_t cell = sgQ[sgQi]; if (sgOwn[cell]) { sgQi++; continue; }
    int i = sgAlloc(); if (i < 0) break;
    Grain& g = sg[i]; g.tx = cell % 80; g.ty = cell / 80; g.st = 1; g.c = random(4);
    g.x = g.tx * 2 + random(-5, 6); g.y = -random(2, 26); g.vy = 30 + random(40); g.vx = 0;
    sgOwn[cell] = i + 1; sgQi++;
  }
  // the seconds stream
  float s = t.tm_sec + (secF - floorf(secF));
  float sx = 6 + s / 60.f * 148;
  static uint8_t tick = 0;
  for (int n = 0; n < ((++tick & 1) ? 1 : 0); n++) { int i = sgAlloc(); if (i < 0) break; Grain& g = sg[i]; g.st = 3; g.hold = 0; g.c = random(4); g.x = sx + random(-1, 2); g.y = SG_Y0 + 86; /* starts under the info rows */ g.vx = random(-4, 5); g.vy = 8; }
  // saturated on purpose: the panel washes pale yellows out to white (checked with the camera)
  const uint16_t SAND[4] = {C565(240, 168, 52), C565(212, 132, 30), C565(252, 196, 86), C565(186, 112, 28)};
  uint16_t pal[4]; for (int i = 0; i < 4; i++) pal[i] = mixc(T->pri, SAND[i], 30);
  for (int i = 0; i < SG_N; i++) {
    Grain& g = sg[i]; if (!g.st) continue;
    if (g.st == 1) {
      float ty = SG_Y0 + g.ty * 2, tx = g.tx * 2;
      g.vy += G * fdt; g.y += g.vy * fdt; g.x += (tx - g.x) * min(1.f, fdt * 7);
      if (g.y >= ty) { g.y = ty; g.x = tx; g.st = 2; }
    } else if (g.st == 3 && g.hold) {
      g.hold--; if (g.hold < 6) g.x += random(-1, 2) * .5f;   // a little shiver before it lets go
    } else if (g.st == 3) {
      g.vy += G * fdt; g.x += g.vx * fdt; g.y += g.vy * fdt;
      int ix = (int)g.x;
      if (ix < 0 || ix >= W - 1 || g.y > CH + 4) { g.st = 0; continue; }
      if (g.y + 2 >= CH - dune[ix]) { dune[ix] = min(22.f, dune[ix] + .9f); dune[ix + 1] = min(22.f, dune[ix + 1] + .9f); g.st = 0; continue; }
    }
    spr.fillRect((int)g.x, (int)g.y, 2, 2, pal[g.c]);
  }
  for (int pass = 0; pass < 3; pass++) {                   // dune: slide down to a natural slope, then slowly sink
    if (pass & 1) { for (int x = W - 2; x >= 0; x--) { float d = dune[x] - dune[x + 1]; if (fabsf(d) > .8f) { dune[x] -= d * .3f; dune[x + 1] += d * .3f; } } }
    else          { for (int x = 0; x < W - 1; x++)  { float d = dune[x] - dune[x + 1]; if (fabsf(d) > .8f) { dune[x] -= d * .3f; dune[x + 1] += d * .3f; } } }
  }
  for (int x = 0; x < W; x++) {
    if (dune[x] > 3) dune[x] -= (dune[x] > 14 ? 4.f : 1.6f) * fdt;
    int h = (int)dune[x];
    if (h > 0) { spr.drawFastVLine(x, CH - h, h, mixc(pal[1], bgv(CH - 1), 200)); spr.drawPixel(x, CH - h, pal[2]); }
  }
  // info, drawn over the dune so it always reads: weather · date · battery, then the next alarm / a running timer
  const int IY = SG_Y0 + 64; char b[24];
  uint16_t ink = mixc(T->txt, pal[2], 200);
  Wx w = wxCopy();
  if (w.valid) { drawWxIcon(wxIcon(w.code), 11, IY + 4, .3f, w.day, bgv(IY + 4)); snprintf(b, sizeof b, "%d", (int)lroundf(w.t)); degText(b, 21, IY - 3, 2, ink, TL_DATUM); }
  char ds[20]; fmtShortDate(ds, sizeof ds, t);
  txt(ds, 82, IY + 4, 1, T->sub, MC_DATUM);
  if (R.hasBatt) { snprintf(b, sizeof b, "%u%%", battPct()); txt(b, 156, IY + 4, 1, T->sub, MR_DATUM); }
  const char* lab = nullptr; char v[16] = "";
  if (R.pomState == PS_RUN)      { lab = PH_TXT[R.pomPhase]; fmtDur(v, sizeof v, pomRemaining()); }
  else if (R.tmrState == TS_RUN) { lab = g_lang_fr ? "MINUTEUR" : "TIMER"; fmtDur(v, sizeof v, tmrRemaining()); }
  else if (R.swRun)              { lab = g_lang_fr ? "CHRONO" : "STOPWATCH"; fmtDur(v, sizeof v, (int32_t)(swElapsed() / 1000)); }
  else { uint8_t ai = 0; uint32_t n = nowS(), a = alarmNext(n, &ai);
    if (a) { time_t ae = a; struct tm tt; localtime_r(&ae, &tt); fmtHM(v, sizeof v, tt.tm_hour, tt.tm_min, S.h24); lab = alName[ai][0] ? alName[ai] : (g_lang_fr ? "REVEIL" : "ALARM"); } }
  if (lab) {
    snprintf(b, sizeof b, "%s %s", lab, v); int tw = spr.textWidth(b, 1);
    int x0 = 80 - (tw + 10) / 2; iconBell(x0 + 3, IY + 17, T->acc); txt(b, x0 + 10, IY + 14, 1, ink);
  }
  if (!S.h24 && R.timeSynced) txt(t.tm_hour < 12 ? "AM" : "PM", 156, 2, 1, T->sub, TR_DATUM);
}
// One tap on the clock page: each living face reacts
void lfSeed(float dens);
void sandShake();
extern uint8_t* lfA;
void bdTap();
void faceTap() {
  uint32_t ms = millis();
  switch (S.face) {
    case 7: if (!timelapseOn()) tlAt = ms; break;                         // the next 24 hours in 12 seconds
    case 8: sandShake(); break;
    case 9: if (lfA) lfSeed(.35f); break;
    case 11: bdTap(); break;                                            // the worker waves (or wakes up)                               // a burst of new life
    default: break;
  }
}
void sandShake() {                                        // every grain lets go, then the time pours back in
  if (!sg) return;
  for (int i = 0; i < SG_N; i++) { Grain& g = sg[i]; if (g.st == 1 || g.st == 2) { g.st = 3; g.vx = random(-40, 41); g.vy = -random(20, 90); g.hold = random(0, 10); } }
  memset(sgOwn, 0, 80 * 28 * sizeof(uint16_t)); sgKey[0] = 0;
}

// ─── LIFE: Conway's Game of Life growing around the time ───────────────────
// The digits are cells that never die, so the simulation keeps colliding with them: every minute the shape
// it grows around changes. Dead cells leave a fading trail. When the world goes quiet it is re-seeded.
#define LF_W 80
#define LF_H 56
uint8_t* lfA = nullptr; uint8_t* lfB = nullptr;          // bit7 = alive, low 7 bits = trail / age
uint8_t  lfWall[LF_W * LF_H]; char lfKey[8] = ""; uint32_t lfStepAt = 0, lfQuietSince = 0; uint16_t lfLastPop = 0; uint32_t lfGen = 0;
void lfSeed(float dens) { for (int i = 0; i < LF_W * LF_H; i++) if (lfWall[i] != 1 && random(1000) < dens * 1000) lfA[i] = 0x80 | 60; }
void faceLife(const struct tm& t, float secF) {
  if (!lfA) { lfA = (uint8_t*)calloc(LF_W * LF_H, 1); lfB = (uint8_t*)calloc(LF_W * LF_H, 1); if (!lfA || !lfB) { free(lfA); free(lfB); lfA = lfB = nullptr; faceNeon(t, secF); return; } lfSeed(.3f); }
  char key[8];
  if (R.timeSynced) fmtHM(key, sizeof key, t.tm_hour, t.tm_min, S.h24); else strcpy(key, "--:--");
  if (strcmp(key, lfKey)) {                               // new minute: new walls, and a fresh sprinkle of life
    strcpy(lfKey, key);
    static uint8_t m[80 * 28]; sandMask(key, m);
    memset(lfWall, 0, sizeof lfWall);
    for (int y = 0; y < 28; y++) for (int x = 0; x < 80; x++) if (m[y * 80 + x]) lfWall[(y + 12) * LF_W + x] = 1;
    for (int y = 1; y < LF_H - 1; y++) for (int x = 1; x < LF_W - 1; x++) {    // halo (value 2): cells touching a digit draw dim
      int i = y * LF_W + x; if (lfWall[i] == 1) continue;
      for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) if (lfWall[i + dy * LF_W + dx] == 1) { lfWall[i] = 2; dy = dx = 2; }
    }
    lfSeed(.12f);
  }
  uint32_t ms = millis();
  if (ms - lfStepAt >= 90) {                              // ~11 generations a second
    lfStepAt = ms; lfGen++;
    uint16_t pop = 0;
    for (int y = 0; y < LF_H; y++) {
      int ym = (y + LF_H - 1) % LF_H * LF_W, y0 = y * LF_W, yp = (y + 1) % LF_H * LF_W;
      for (int x = 0; x < LF_W; x++) {
        int xm = (x + LF_W - 1) % LF_W, xp = (x + 1) % LF_W;
        auto al = [&](int i) { return (lfA[i] >> 7) | (lfWall[i] & 1); };
        int n = al(ym + xm) + al(ym + x) + al(ym + xp) + al(y0 + xm) + al(y0 + xp) + al(yp + xm) + al(yp + x) + al(yp + xp);
        uint8_t c = lfA[y0 + x]; bool alive = c & 0x80;
        bool next = lfWall[y0 + x] != 1 && (n == 3 || (alive && n == 2));
        uint8_t tr = c & 0x7F;
        if (next) { lfB[y0 + x] = 0x80 | (alive ? min(127, tr + 4) : 0); pop++; }
        else lfB[y0 + x] = alive ? 40 : (tr > 3 ? tr - 4 : 0);          // just died: start a fading trail
      }
    }
    uint8_t* tmp = lfA; lfA = lfB; lfB = tmp;
    if (abs((int)pop - (int)lfLastPop) > 2) lfQuietSince = ms;      // still evolving?
    lfLastPop = pop;
    if (pop < 30 || ms - lfQuietSince > 8000) { lfSeed(.2f); lfQuietSince = ms; }
  }
  // draw straight into the frame buffer: 2x2 px per cell
  uint16_t* fb = (uint16_t*)spr.getPointer(); if (!fb) return;
  uint16_t young = T->acc, old = T->pri, wall = COL_WHITE;
  for (int y = 0; y < LF_H; y++) {
    int py = SB + y * 2; uint16_t bg = bgv(y * 2);
    for (int x = 0; x < LF_W; x++) {
      int px = curDX + x * 2; if (px < 0 || px >= W - 1) continue;
      uint8_t c = lfA[y * LF_W + x]; uint16_t col;
      uint8_t wl = lfWall[y * LF_W + x];
      if (wl == 1) col = blend565(wall, bg, 235);
      else if (c & 0x80) col = blend565(old, young, (uint8_t)min(255, (c & 0x7F) * 8));   // newborn = accent, old = primary
      else if (c) col = blend565(old, bg, (uint8_t)(c * 2));                               // trail
      else continue;
      if (wl == 2) col = blend565(col, bg, 70);                                            // quiet halo keeps the digits readable
      uint16_t sw = (uint16_t)((col >> 8) | (col << 8));
      uint16_t* p = fb + py * W + px; p[0] = sw; p[1] = sw; p[W] = sw; p[W + 1] = sw;
    }
  }
  char ds[20]; snprintf(ds, sizeof ds, "gen %lu", (unsigned long)lfGen);
  txt(ds, 156, 104, 1, T->dim, BR_DATUM);
  if (!S.h24 && R.timeSynced) txt(t.tm_hour < 12 ? "AM" : "PM", 156, 2, 1, T->sub, TR_DATUM);
}

// ─── DAY: today on a 24-hour dial ──────────────────────────────────────────
// Midnight at the bottom, noon at the top, so the sun's arc crosses the top left to right like the real sky.
// Daylight from your real sunrise/sunset, twilight bands, forecast temperature dots and rain ticks for the next
// 12 hours, your alarms as markers, and a "now" hand carrying the sun or the moon.
static inline void dayPt(int cx, int cy, float r, float h, float& x, float& y) { float a = h * 15 * DEG2RAD; x = cx - sinf(a) * r; y = cy + cosf(a) * r; }
static void dayArc(int cx, int cy, int r, int ir, float h0, float h1, uint16_t c, uint16_t bg) {   // hours, wraps midnight
  int a0 = (int)(h0 * 15 + .5f) % 360, a1 = (int)(h1 * 15 + .5f) % 360;
  if (a0 == a1) return;
  if (a0 < a1) wArc(cx, cy, r, ir, a0, a1, c, bg, false);
  else { wArc(cx, cy, r, ir, a0, 360, c, bg, false); if (a1 > 0) wArc(cx, cy, r, ir, 0, a1, c, bg, false); }
}
void faceDay(const struct tm& t, float secF) {
  const int cx = 54, cy = 56, R0 = 50, R1 = 41;
  uint16_t b0 = bgv(cy);
  SunInfo si = sunToday(); Wx w = wxCopy();
  float now = t.tm_hour + t.tm_min / 60.f + t.tm_sec / 3600.f;
  uint16_t night = mixc(T->pri, b0, 34), twi = mixc(T->pri, b0, 90), day = mixc(C565(255, 196, 70), T->pri, 140);
  wArc(cx, cy, R0, R1, 0, 360, night, b0, false);
  if (si.rise >= 0 && si.set >= 0) {
    if (si.dawn >= 0) dayArc(cx, cy, R0, R1, si.dawn / 60.f, si.rise / 60.f, twi, b0);
    if (si.dusk >= 0) dayArc(cx, cy, R0, R1, si.set / 60.f, si.dusk / 60.f, twi, b0);
    dayArc(cx, cy, R0, R1, si.rise / 60.f, si.set / 60.f, day, b0);
  }
  for (int h = 0; h < 24; h++) {                                   // hour ticks; every 6 h a label instead of a tick
    if (h % 6 == 0) continue;
    float x0, y0, x1, y1; dayPt(cx, cy, R1 - 2, h, x0, y0); dayPt(cx, cy, R1 - 4, h, x1, y1);
    spr.drawLine(x0, y0, x1, y1, T->dim);
  }
  txt("12", cx, cy - R1 + 7, 1, T->sub, MC_DATUM); txt("0", cx, cy + R1 - 6, 1, T->sub, MC_DATUM);
  txt("6", cx - R1 + 6, cy, 1, T->sub, MC_DATUM); txt("18", cx + R1 - 8, cy, 1, T->sub, MC_DATUM);
  if (w.valid) {                                                   // forecast: temperature dots outside, rain ticks inside the ring
    int mn = 999, mx = -999; for (int i = 0; i < 12; i++) { mn = min<int>(mn, w.hT[i]); mx = max<int>(mx, w.hT[i]); }
    for (int i = 0; i < 12; i++) {
      float h = (w.h0 + i) % 24 + .5f, x, y;
      uint8_t f = mx > mn ? (uint8_t)((w.hT[i] - mn) * 255 / (mx - mn)) : 128;
      dayPt(cx, cy, R0 + 4, h, x, y); spr.fillSmoothCircle(x, y, 1.6f, mixc(C565(255, 120, 60), C565(90, 170, 255), f), bgv((int)y));
      if (w.hP[i] >= 10) { float x2, y2; dayPt(cx, cy, R1 - 1 - w.hP[i] * 8 / 100, h, x2, y2); float x3, y3; dayPt(cx, cy, R1 - 1, h, x3, y3);
        wLine(x3, y3, x2, y2, 1.5f, C565(90, 170, 255), b0); }
    }
  }
  for (int i = 0; i < ALARM_N; i++) if (S.al[i].on) {               // alarms: small bells on the outer edge
    float x, y; dayPt(cx, cy, R0 + 1, S.al[i].h + S.al[i].m / 60.f, x, y); spr.fillSmoothCircle(x, y, 3.5f, T->acc, bgv((int)y)); spr.fillSmoothCircle(x, y, 1.5f, COL_WHITE, T->acc);
  }
  float hx, hy; dayPt(cx, cy, (R0 + R1) / 2.f, now, hx, hy);       // now hand with the sun or the moon on it
  float ix, iy; dayPt(cx, cy, R1 - 9, now, ix, iy);              // a short needle at the ring, clear of the time text
  wLine(ix, iy, hx, hy, 2.f, T->txt, b0);
  bool isDay = si.rise >= 0 && si.set >= 0 && now * 60 >= si.rise && now * 60 < si.set;
  if (isDay) { spr.fillSmoothCircle(hx, hy, 6, mixc(C565(255, 200, 40), b0, 120), b0); spr.fillSmoothCircle(hx, hy, 4, C565(255, 220, 90), b0); }
  else { spr.fillSmoothCircle(hx, hy, 5, C565(230, 230, 210), b0); spr.fillSmoothCircle(hx + 2, hy - 2, 4, mixc(night, b0, 128), C565(230, 230, 210)); }
  char b[24];
  if (R.timeSynced) fmtHM(b, sizeof b, t.tm_hour, t.tm_min, S.h24); else strcpy(b, "--:--");
  txt(b, cx, cy - 4, 4, T->txt, MC_DATUM);
  char ds[12]; snprintf(ds, sizeof ds, "%s %02d", shortDay(t.tm_wday), t.tm_mday); txt(ds, cx, cy + 14, 1, T->sub, MC_DATUM);
  // right column: the day in numbers
  const int X = 113; int y = 4;
  auto row = [&](const char* lab, const char* val, uint16_t vc) { txt(lab, X, y, 1, T->sub); txt(val, X, y + 10, 2, vc); y += 28; };
  if (si.rise >= 0) { fmtHM(b, sizeof b, si.rise / 60, si.rise % 60, S.h24); row(g_lang_fr ? "LEVER" : "SUNRISE", b, T->txt); fmtHM(b, sizeof b, si.set / 60, si.set % 60, S.h24); row(g_lang_fr ? "COUCHER" : "SUNSET", b, T->txt);
    int left = isDay ? si.set - (int)(now * 60) : -1;
    if (left > 0) { snprintf(b, sizeof b, "%dh%02dm", left / 60, left % 60); row(g_lang_fr ? "NUIT DS" : "DARK IN", b, T->acc); }
    else { snprintf(b, sizeof b, "%dh%02dm", (int)si.dayLen, (int)((si.dayLen - (int)si.dayLen) * 60)); row(g_lang_fr ? "JOUR" : "DAYLIGHT", b, T->acc); } }
  if (w.valid) { snprintf(b, sizeof b, g_lang_fr ? "M%d m%d" : "H%d L%d", w.dMax[0] / 10, w.dMin[0] / 10); txt(b, X, y, 1, T->sub); }
}

#include "sulphon_builder.h"

void pageClock() {
  struct tm t; localNow(t);
  struct timeval tv; gettimeofday(&tv, nullptr);
  float secF = t.tm_sec + tv.tv_usec / 1e6f;
  // Sand (~33 KB) and Life (~9 KB) give their memory back when not shown: HTTPS weather needs the heap
  if (S.face != 8 && sg) { free(sg); free(sgOwn); sg = nullptr; sgOwn = nullptr; sgKey[0] = 0; sgQn = sgQi = 0; }
  if (S.face != 9 && lfA) { free(lfA); free(lfB); lfA = lfB = nullptr; lfKey[0] = 0; }
  switch (S.face) {
    case 0: faceNeon(t, secF); break;   case 1: faceAnalog(t, secF); break;
    case 2: faceOrbit(t, secF); break;  case 3: faceRetro(t, secF); break;
    case 4: faceRings(t, secF); break;  case 5: faceWords(t, secF); break;
    case 7: faceWindow(t, secF); break; case 8: faceSand(t, secF); break;
    case 9: faceLife(t, secF); break;   case 10: faceDay(t, secF); break;
    case 11: faceBuilder(t, secF); break;
    default: faceMatrix(t, secF); break;
  }
}
