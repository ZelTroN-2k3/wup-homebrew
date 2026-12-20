/* wup_sim_glue.c: Engine globals, French advisor strings, budget/tax, scenarios & LittleFS saves for Micropolis. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "wup.h"
#include "sim.h"
#include "animtab.h"
#include "micropolis_assets.h"
#include "wup_micropolis.h"

/* ---------------- Globals expected by the Micropolis engine ---------------- */
static Sim g_sim;
static SimView g_editor_view;
Sim *sim = &g_sim;

char *CityName = NULL;
char *CityFileName = NULL;
QUAD TotalFunds = 20000;
short GameLevel = 0;
short ScenarioID = 0;
short MesNum = 0;
short SimSpeed = 2;
short SimMetaSpeed = 2;
short NoDisasters = 0;
short autoBulldoze = 1;
short autoBudget = 1;
short UserSoundOn = 1;
short flagBlink = 1;
int TilesAnimated = 0;
int DoAnimation = 1;
int DoMessages = 1;
int DoNotices = 1;
int DoOverlay = 1;
int sim_paused = 0;
int sim_paused_speed = 2;
int sim_skips = 0;
int sim_skip = 0;
int UpdateDelayed = 0;
int WireMode = 0;
int MultiPlayerMode = 0;
int SugarMode = 0;
int BobHeight = 8;
int DynamicData[32];
short Dozing = 0;
short MustUpdateFunds = 0;
short MustUpdateOptions = 0;
short EvalChanged = 0;
short NewGraph = 0;
short InitSimLoad = 0;
short Graph10Max = 0, Graph120Max = 0;
unsigned char *History10[HISTORIES];
unsigned char *History120[HISTORIES];
struct timeval start_time;

float roadPercent = 1.0f, policePercent = 1.0f, firePercent = 1.0f;
QUAD roadMaxValue = 0, policeMaxValue = 0, fireMaxValue = 0;
QUAD LastCityTime = -1, LastCityMonth = -1, LastCityYear = -1, LastFunds = -1;
QUAD LastR = -999999, LastC = -999999, LastI = -999999;

short PdestX = 0, PdestY = 0;
short CdestX = 0, CdestY = 0;
short CopFltCnt = 0, GodCnt = 0;
short GdestX = 0, GdestY = 0, GorgX = 0, GorgY = 0;
short GodControl = -1, CopControl = -1;

/* ---------------- UI feedback state ---------------- */
char mp_ticker_msg[128] = "Bienvenue dans Micropolis Pro ! Touchez la carte au stylet pour construire.";
uint32_t mp_ticker_time_ms = 0;
char mp_query_line1[96] = "";
char mp_query_line2[96] = "";
int  mp_query_active = 0;
int  mp_query_tx = 0, mp_query_ty = 0;
int  mp_autogoto_pending = 0;
int  mp_autogoto_tx = 0, mp_autogoto_ty = 0;
int  mp_shake_frames = 0;
int  mp_scenario_result = 0;
char mp_city_name[32] = "Azurville";
int  mp_loan_count = 0;

mp_prefs_t mp_prefs = {
    .theme_light  = 0,
    .pal_modern   = 1,
    .time_mode    = 0,
    .weather_mode = 0,
    .smooth_2x    = 1,
    .music_on     = 1,
    .sfx_on       = 1,
    .auto_doze    = 1,
    .auto_save    = 1
};

static const char *SAVE_DIR  = "/save/micropolis";
static const char *PREFS_PATH = "/save/micropolis/prefs.cfg";

static const char *const CITY_PRESETS[] = {
    "Azurville", "Neo-Paris", "Port-Soleil", "Belhorizon",
    "Val-Emeraude", "Lumiere-sur-Mer", "Mont-Clair", "Metropolia"
};
static int city_preset_idx = 0;

const char *mp_next_city_preset(void) {
    city_preset_idx = (city_preset_idx + 1) % (int)(sizeof(CITY_PRESETS) / sizeof(CITY_PRESETS[0]));
    return CITY_PRESETS[city_preset_idx];
}

void mp_prefs_load(void) {
    if (!wup_fs_ok()) return;
    char buf[128];
    int n = fs_read(PREFS_PATH, 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = '\0';
    int v[9];
    if (sscanf(buf, "%d %d %d %d %d %d %d %d %d",
               &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8]) == 9) {
        mp_prefs.theme_light  = v[0] ? 1 : 0;
        mp_prefs.pal_modern   = v[1] ? 1 : 0;
        mp_prefs.time_mode    = (v[2] >= 0 && v[2] <= 3) ? v[2] : 0;
        mp_prefs.weather_mode = (v[3] >= 0 && v[3] <= 4) ? v[3] : 0;
        mp_prefs.smooth_2x    = v[4] ? 1 : 0;
        mp_prefs.music_on     = v[5] ? 1 : 0;
        mp_prefs.sfx_on       = v[6] ? 1 : 0;
        mp_prefs.auto_doze    = v[7] ? 1 : 0;
        mp_prefs.auto_save    = v[8] ? 1 : 0;
    }
    autoBulldoze = (short)mp_prefs.auto_doze;
    UserSoundOn  = (short)mp_prefs.sfx_on;
    mp_audio_set_music(mp_prefs.music_on);
}

void mp_prefs_save(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, SAVE_DIR);
    char buf[128];
    int n = snprintf(buf, sizeof buf, "%d %d %d %d %d %d %d %d %d\n",
                     mp_prefs.theme_light, mp_prefs.pal_modern, mp_prefs.time_mode,
                     mp_prefs.weather_mode, mp_prefs.smooth_2x, mp_prefs.music_on,
                     mp_prefs.sfx_on, mp_prefs.auto_doze, mp_prefs.auto_save);
    if (n > 0) fs_write(PREFS_PATH, buf, (uint32_t)n);
}

int mp_sim_take_loan(void) {
    if (mp_loan_count >= MP_MAX_LOANS) {
        snprintf(mp_ticker_msg, sizeof mp_ticker_msg, "Plafond d emprunts atteint (%d/%d).", mp_loan_count, MP_MAX_LOANS);
        mp_audio_play("uhuh");
        return 0;
    }
    mp_loan_count++;
    SetFunds((int)TotalFunds + MP_LOAN_AMOUNT);
    snprintf(mp_ticker_msg, sizeof mp_ticker_msg,
             "Emprunt +$%d accorde ! Interets : $%d/an (%d/%d).",
             MP_LOAN_AMOUNT, mp_loan_count * MP_LOAN_INT, mp_loan_count, MP_MAX_LOANS);
    mp_audio_play_chime(1);
    return 1;
}

int mp_sim_repay_loan(void) {
    if (mp_loan_count <= 0) {
        snprintf(mp_ticker_msg, sizeof mp_ticker_msg, "Aucun emprunt en cours a rembourser.");
        mp_audio_play("uhuh");
        return 0;
    }
    if (TotalFunds < MP_LOAN_AMOUNT) {
        snprintf(mp_ticker_msg, sizeof mp_ticker_msg, "Fonds insuffisants ($%d requis pour rembourser).", MP_LOAN_AMOUNT);
        mp_audio_play("uhuh");
        return 0;
    }
    mp_loan_count--;
    SetFunds((int)TotalFunds - MP_LOAN_AMOUNT);
    snprintf(mp_ticker_msg, sizeof mp_ticker_msg,
             "Emprunt de $%d rembourse ! Reste : %d/%d.", MP_LOAN_AMOUNT, mp_loan_count, MP_MAX_LOANS);
    mp_audio_play_chime(1);
    return 1;
}

/* ---------------- French Localization Tables ---------------- */
static const char *const MONTHS_FR[12] = {
    "Jan", "Fev", "Mar", "Avr", "Mai", "Juin",
    "Juil", "Aout", "Sep", "Oct", "Nov", "Dec"
};

static const char *const CLASSES_FR[6] = {
    "VILLAGE", "BOURG", "VILLE", "CAPITALE", "METROPOLE", "MEGALOPOLE"
};

static const char *const PROBLEMS_FR[PROBNUM] = {
    "Criminalite", "Pollution", "Logement", "Impots",
    "Trafic", "Chomage", "Incendies", "", "", ""
};

/* stri.301 (1..49) */
static const char *const MSG_301_FR[50] = {
    "",
    "Plus de zones Residentielles necessaires.",
    "Plus de zones Commerciales necessaires.",
    "Plus de zones Industrielles necessaires.",
    "Plus de routes necessaires.",
    "Reseau ferroviaire insuffisant.",
    "Construisez une Centrale Electrique !",
    "Les habitants reclament un Stade.",
    "L industrie reclame un Port maritime.",
    "Le commerce reclame un Aeroport.",
    "Pollution tres elevee !",
    "Criminalite tres elevee !",
    "Embouteillages frequents signales.",
    "Les citoyens reclament des Pompiers.",
    "Les citoyens reclament la Police.",
    "Coupures de courant ! Verifiez l energie.",
    "Citoyens mecontents : impots trop eleves !",
    "Routes en mauvais etat : manque de budget.",
    "Les pompiers manquent de budget.",
    "La police manque de budget.",
    "INCENDIE signale !",
    "UN MONSTRE a ete apercu !!",
    "TORNADE signalee !!",
    "SEISME majeur signale !!!",
    "Un avion s est ecrase !",
    "Naufrage d un navire signale !",
    "Un train a deraille !",
    "Un helicoptere s est ecrase !",
    "Taux de chomage eleve.",
    "VOTRE VILLE EST EN FAILLITE !",
    "Bombardement incendiaire signale !",
    "Il faut plus de parcs.",
    "Explosion detectee !",
    "Fonds insuffisants pour construire cela.",
    "Rasez d abord cette zone au bulldozer.",
    "La population atteint 2 000 habitants !",
    "La population atteint 10 000 habitants !",
    "La population atteint 50 000 habitants !",
    "La population atteint 100 000 habitants !",
    "La population atteint 500 000 habitants !",
    "Surtension : construisez une autre centrale.",
    "Trafic tres dense signale.",
    "INONDATION signalee !!",
    "FUSION NUCLEAIRE en cours !!!",
    "Emeutes dans les rues !!",
    "Fin de la demo.",
    "Son desactive.",
    "Mode solo.",
    "Nouvelle ville creee !",
    "Ville sauvegardee chargee !"
};

/* stri.219 (1..27) */
static const char *const ZONE_219_FR[28] = {
    "",
    "Terrain nu", "Eau", "Foret", "Decombres",
    "Inondation", "Dechets radioactifs", "Incendie", "Route",
    "Ligne electrique", "Voie ferree", "Zone Residentielle", "Zone Commerciale",
    "Zone Industrielle", "Port maritime", "Aeroport", "Centrale Charbon",
    "Caserne Pompiers", "Commissariat Police", "Stade", "Centrale Nucleaire",
    "Pont mobile", "Radar", "Fontaine", "Zone Industrielle",
    "Match de foot !", "Pont mobile", "Uranium 238"
};

/* stri.202 (1..20) */
static const char *const DENS_202_FR[21] = {
    "",
    "Faible", "Moyenne", "Elevee", "Tres elevee",
    "Taudi", "Modeste", "Moyenne", "Haute",
    "Sur", "Faible", "Moderee", "Dangereux",
    "Nulle", "Moderee", "Forte", "Tres forte",
    "En baisse", "Stable", "Lente", "Rapide"
};

const char *mp_month_fr(int m) { return MONTHS_FR[(m >= 0 && m < 12) ? m : 0]; }
const char *mp_class_fr(int cls) { return CLASSES_FR[(cls >= 0 && cls < 6) ? cls : 0]; }
const char *mp_problem_fr(int p) { return (p >= 0 && p < PROBNUM) ? PROBLEMS_FR[p] : ""; }

void GetIndString(char *str, int id, short num) {
    if (!str) return;
    if (id == 301 && num >= 1 && num < 50) {
        strcpy(str, MSG_301_FR[num]);
    } else if (id == 219 && num >= 1 && num < 28) {
        strcpy(str, ZONE_219_FR[num]);
    } else if (id == 202 && num >= 1 && num < 21) {
        strcpy(str, DENS_202_FR[num]);
    } else {
        str[0] = '\0';
    }
}

/* ---------------- Allocation / Mac Helpers ---------------- */
Ptr NewPtr(int size) {
    return (Ptr)calloc(1, (size_t)(size > 0 ? size : 1));
}

/* ---------------- Engine Callback Hooks (dispatched via Eval from s_msg.c & w_tool.c) ---------------- */
static const char *parse_braced(const char *p, char *out, int max) {
    while (*p == ' ') p++;
    if (*p != '{') { out[0] = '\0'; return p; }
    p++;
    int n = 0;
    while (*p && *p != '}') {
        if (n + 1 < max) out[n++] = *p;
        p++;
    }
    out[n] = '\0';
    if (*p == '}') p++;
    return p;
}

void Eval(const char *cmd) {
    if (!cmd) return;
    if (strncmp(cmd, "UISetMessage ", 13) == 0) {
        char msg[128];
        parse_braced(cmd + 13, msg, (int)sizeof msg);
        if (msg[0]) {
            snprintf(mp_ticker_msg, sizeof mp_ticker_msg, "%s", msg);
            mp_ticker_time_ms = wup_us() / 1000u;
        }
    } else if (strncmp(cmd, "UIAutoGoto ", 11) == 0) {
        int gx = 0, gy = 0;
        if (sscanf(cmd + 11, "%d %d", &gx, &gy) == 2 && autoGo) {
            if (gx >= 0 && gx < WORLD_X && gy >= 0 && gy < WORLD_Y) {
                mp_autogoto_tx = gx;
                mp_autogoto_ty = gy;
                mp_autogoto_pending = 1;
            }
        }
    } else if (strncmp(cmd, "UIShowZoneStatus ", 17) == 0) {
        char z[48], s0[32], s1[32], s2[32], s3[32], s4[32];
        const char *p = cmd + 17;
        p = parse_braced(p, z,  (int)sizeof z);
        p = parse_braced(p, s0, (int)sizeof s0);
        p = parse_braced(p, s1, (int)sizeof s1);
        p = parse_braced(p, s2, (int)sizeof s2);
        p = parse_braced(p, s3, (int)sizeof s3);
        p = parse_braced(p, s4, (int)sizeof s4);
        int qx = 0, qy = 0;
        sscanf(p, "%d %d", &qx, &qy);
        int pwr = (TestBounds(qx, qy) && (Map[qx][qy] & PWRBIT)) ? 1 : 0;
        snprintf(mp_query_line1, sizeof mp_query_line1,
                 "%s (%d,%d) Courant:%s Dens:%s", z, qx, qy, pwr ? "OUI" : "NON", s0);
        snprintf(mp_query_line2, sizeof mp_query_line2,
                 "Val:%s Crime:%s Pol:%s Croiss:%s", s1, s2, s3, s4);
        mp_query_tx = qx;
        mp_query_ty = qy;
        mp_query_active = 1;
        snprintf(mp_ticker_msg, sizeof mp_ticker_msg, "%s | %s", mp_query_line1, mp_query_line2);
    } else if (strncmp(cmd, "UIDidTool", 9) == 0) {
        if (!UserSoundOn) return;
        const char *nm = cmd + 9;
        if (strncmp(nm, "Road", 4) == 0) mp_audio_play("road");
        else if (strncmp(nm, "Rail", 4) == 0) mp_audio_play("rail");
        else if (strncmp(nm, "Wire", 4) == 0) mp_audio_play("wire");
        else if (strncmp(nm, "Park", 4) == 0) mp_audio_play("park");
        else if (strncmp(nm, "Res", 3) == 0 || strncmp(nm, "Com", 3) == 0 || strncmp(nm, "Ind", 3) == 0) {
            mp_audio_play("zone"); mp_rumble_pulse(25);
        } else if (strncmp(nm, "Pol", 3) == 0) { mp_audio_play("police"); mp_rumble_pulse(35); }
        else if (strncmp(nm, "Fire", 4) == 0) { mp_audio_play("fire"); mp_rumble_pulse(35); }
        else if (strncmp(nm, "Coal", 4) == 0) { mp_audio_play("coal"); mp_rumble_pulse(45); }
        else if (strncmp(nm, "Nuc", 3) == 0)  { mp_audio_play("nuclear"); mp_rumble_pulse(50); }
        else if (strncmp(nm, "Stad", 4) == 0) { mp_audio_play("stadium"); mp_rumble_pulse(45); }
        else if (strncmp(nm, "Seap", 4) == 0) { mp_audio_play("seaport"); mp_rumble_pulse(45); }
        else if (strncmp(nm, "Airp", 4) == 0) { mp_audio_play("airport"); mp_rumble_pulse(55); }
        else if (strncmp(nm, "Dozr", 4) == 0) { mp_audio_play("bulldozer"); mp_rumble_pulse(30); }
        else if (strncmp(nm, "Qry", 3) == 0)  { mp_audio_play("query"); }
        else mp_audio_play("build");
    } else if (strncmp(cmd, "UILoseGame", 10) == 0) {
        mp_scenario_result = -1;
        snprintf(mp_ticker_msg, sizeof mp_ticker_msg, "Scenario echoue ! Essayez a nouveau.");
    } else if (strncmp(cmd, "UIWinGame", 9) == 0) {
        mp_scenario_result = 1;
        snprintf(mp_ticker_msg, sizeof mp_ticker_msg, "FELICITATIONS ! Scenario reussi !");
        mp_audio_play("stadium");
    }
}

void MakeSound(const char *channel, const char *id) {
    (void)channel;
    if (!UserSoundOn || !id) return;
    if (strncmp(id, "Explosion-High", 14) == 0) { mp_audio_play("explosion_high"); mp_rumble_pulse(110); }
    else if (strncmp(id, "Explosion-Low", 13) == 0) { mp_audio_play("explosion_low"); mp_rumble_pulse(80); }
    else if (strncmp(id, "Siren", 5) == 0) { mp_audio_play("siren"); mp_rumble_pulse(70); }
    else if (strncmp(id, "Monster", 7) == 0) { mp_audio_play("monster"); mp_rumble_pulse(130); }
    else if (strncmp(id, "Honk", 4) == 0) { mp_audio_play("honk"); }
    else if (strncmp(id, "HeavyTraffic", 12) == 0) { mp_audio_play("honk"); }
    else if (strncmp(id, "UhUh", 4) == 0 || strncmp(id, "Sorry", 5) == 0) { mp_audio_play("uhuh"); }
    else { mp_audio_play("build"); }
}

void MakeSoundOn(SimView *view, const char *channel, const char *id) {
    (void)view;
    MakeSound(channel, id);
}

void DoEarthQuake(void) {
    MakeSound("city", "Explosion-Low");
    mp_shake_frames = 45;
    mp_rumble_pulse(300);
}

void DropFireBombs(void) {
    MakeFire();
    MakeFire();
}

/* ---------------- Funds / Budget / Speed / Difficulty ---------------- */
void Spend(int dollars) {
    SetFunds((int)TotalFunds - dollars);
}

void SetFunds(int dollars) {
    TotalFunds = dollars;
    UpdateFunds();
}

void UpdateFunds(void) {
    MustUpdateFunds = 1;
}

void InitFundingLevel(void) {
    firePercent = 1.0f;
    policePercent = 1.0f;
    roadPercent = 1.0f;
    MustUpdateFunds = 1;
}

void UpdateBudget(void) {
    /* Recompute spendings cleanly based on current percentages */
    RoadSpend   = (QUAD)((float)RoadFund * roadPercent);
    FireSpend   = (QUAD)((float)FireFund * firePercent);
    PoliceSpend = (QUAD)((float)PoliceFund * policePercent);
    UpdateFundEffects();
}

void UpdateBudgetWindow(void) {
    UpdateBudget();
}

static void apply_annual_budget(void) {
    QUAD fireInt   = (QUAD)((float)FireFund * firePercent);
    QUAD policeInt = (QUAD)((float)PoliceFund * policePercent);
    QUAD roadInt   = (QUAD)((float)RoadFund * roadPercent);
    QUAD total     = fireInt + policeInt + roadInt;
    QUAD yumDuckets = TaxFund + TotalFunds;

    if (yumDuckets >= total) {
        FireSpend   = fireInt;
        PoliceSpend = policeInt;
        RoadSpend   = roadInt;
    } else if (total > 0) {
        if (yumDuckets > roadInt) {
            RoadSpend = roadInt;
            yumDuckets -= roadInt;
            if (yumDuckets > fireInt) {
                FireSpend = fireInt;
                yumDuckets -= fireInt;
                PoliceSpend = yumDuckets > 0 ? yumDuckets : 0;
            } else {
                FireSpend = yumDuckets > 0 ? yumDuckets : 0;
                PoliceSpend = 0;
            }
        } else {
            RoadSpend = yumDuckets > 0 ? yumDuckets : 0;
            FireSpend = 0;
            PoliceSpend = 0;
        }
        if (RoadFund > 0)   roadPercent   = (float)RoadSpend / (float)RoadFund;
        if (FireFund > 0)   firePercent   = (float)FireSpend / (float)FireFund;
        if (PoliceFund > 0) policePercent = (float)PoliceSpend / (float)PoliceFund;
    } else {
        FireSpend = PoliceSpend = RoadSpend = 0;
    }

    QUAD loan_int = (QUAD)(mp_loan_count * MP_LOAN_INT);
    QUAD cashflow = TaxFund - (FireSpend + PoliceSpend + RoadSpend + loan_int);
    Spend((int)(-cashflow));
    UpdateFundEffects();
}

void DoBudget(void) {
    apply_annual_budget();
}

void DoBudgetFromMenu(void) {
    UpdateBudget();
}

int setSpeed(short speed) {
    if (speed < 0) speed = 0;
    if (speed > 3) speed = 3;
    SimMetaSpeed = speed;
    if (sim_paused) {
        sim_paused_speed = speed;
        SimSpeed = 0;
    } else {
        SimSpeed = speed;
    }
    return 0;
}

int setSkips(int skips) {
    sim_skips = skips;
    sim_skip = 0;
    return 0;
}

int SetGameLevel(short level) {
    if (level < 0) level = 0;
    if (level > 2) level = 2;
    GameLevel = level;
    return 0;
}

int SetGameLevelFunds(short level) {
    SetGameLevel(level);
    switch (level) {
        case 0: SetFunds(20000); break;
        case 1: SetFunds(10000); break;
        default: SetFunds(5000); break;
    }
    return 0;
}

void setCityName(char *name) {
    if (!name) return;
    snprintf(mp_city_name, sizeof mp_city_name, "%s", name);
    CityName = mp_city_name;
}
void setAnyCityName(char *name) { setCityName(name); }

/* ---------------- Stubs for unused X11 view/graph/ink hooks ---------------- */
extern int sim_rand(void);
extern void sim_srand(unsigned int seed);
short RandInt(void)           { return (short)sim_rand(); }
void InitGraphMax(void)       {}
void ResetLastKeys(void)      {}
void DoNewGame(void)          {}
void DoUpdateHeads(void)      {}
void doAllGraphs(void)        {}
void drawCurrPercents(void)   {}
void EventuallyRedrawView(SimView *v) { (void)v; }
void ChangeCensus(void)       { CensusChanged = 1; }
void ChangeEval(void)         { EvalChanged = 1; }
void InvalidateMaps(void)     { NewMap = 1; }
void InvalidateEditors(void)  {}
void ActuallyUpdateGraphs(void) { NewGraph = 1; }
void Kick(void)               {}
void DoSetMapState(SimView *v, short s) { (void)v; (void)s; }
void RedrawMaps(void)         {}
void RedrawEditors(void)      {}
void DoScoreCard(void)        {}
void InitGame(void)           {}
Ink *NewInk(void)             { return NULL; }
void StartInk(Ink *i, int x, int y) { (void)i;(void)x;(void)y; }
void AddInk(Ink *i, int x, int y)   { (void)i;(void)x;(void)y; }
void FreeInk(Ink *i)          { (void)i; }
void ViewToPixelCoords(SimView *v, int x, int y, int *ox, int *oy) { (void)v; *ox = x; *oy = y; }
void ViewToTileCoords(SimView *v, int x, int y, int *ox, int *oy)  { (void)v; *ox = x >> 4; *oy = y >> 4; }

/* ---------------- Authentic .cty / Scenario Big-Endian Loader & Saver ---------------- */
static void unpack_be_shorts(const uint8_t *src, short *dst, int count) {
    for (int i = 0; i < count; i++) {
        dst[i] = (short)(((uint16_t)src[2 * i] << 8) | (uint16_t)src[2 * i + 1]);
    }
}

static void pack_be_shorts(const short *src, uint8_t *dst, int count) {
    for (int i = 0; i < count; i++) {
        uint16_t v = (uint16_t)src[i];
        dst[2 * i]     = (uint8_t)(v >> 8);
        dst[2 * i + 1] = (uint8_t)(v & 0xFFu);
    }
}

static int32_t read_mischis_long(int idx) {
    /* Original Mac 32-bit big-endian long stored across MiscHis[idx] (hi) and MiscHis[idx+1] (lo) */
    uint16_t hi = (uint16_t)MiscHis[idx];
    uint16_t lo = (uint16_t)MiscHis[idx + 1];
    return (int32_t)(((uint32_t)hi << 16) | (uint32_t)lo);
}

static void write_mischis_long(int idx, int32_t val) {
    uint32_t u = (uint32_t)val;
    MiscHis[idx]     = (short)(u >> 16);
    MiscHis[idx + 1] = (short)(u & 0xFFFFu);
}

static int load_cty_bytes(const uint8_t *buf, uint32_t sz, int is_scenario) {
    if (!buf || sz < 27120u) return 0;
    const uint8_t *p = buf;
    unpack_be_shorts(p, ResHis, HISTLEN / 2);       p += HISTLEN;
    unpack_be_shorts(p, ComHis, HISTLEN / 2);       p += HISTLEN;
    unpack_be_shorts(p, IndHis, HISTLEN / 2);       p += HISTLEN;
    unpack_be_shorts(p, CrimeHis, HISTLEN / 2);     p += HISTLEN;
    unpack_be_shorts(p, PollutionHis, HISTLEN / 2); p += HISTLEN;
    unpack_be_shorts(p, MoneyHis, HISTLEN / 2);     p += HISTLEN;
    unpack_be_shorts(p, MiscHis, MISCHISTLEN / 2);  p += MISCHISTLEN;
    unpack_be_shorts(p, &Map[0][0], WORLD_X * WORLD_Y);

    if (!is_scenario) {
        int32_t funds = read_mischis_long(50);
        int32_t ctime = read_mischis_long(8);
        SetFunds(funds);
        CityTime = (ctime >= 0) ? ctime : 0;
        autoBulldoze = MiscHis[52] ? 1 : 0;
        autoBudget   = MiscHis[53] ? 1 : 0;
        autoGo       = MiscHis[54] ? 1 : 0;
        UserSoundOn  = MiscHis[55] ? 1 : 0;
        CityTax      = MiscHis[56];
        if (CityTax < 0 || CityTax > 20) CityTax = 7;
        SimSpeed = MiscHis[57];
        if (SimSpeed < 0 || SimSpeed > 3) SimSpeed = 2;
        int32_t pp = read_mischis_long(58);
        int32_t fp = read_mischis_long(60);
        int32_t rp = read_mischis_long(62);
        policePercent = (pp >= 0 && pp <= 65536) ? ((float)pp / 65536.0f) : 1.0f;
        firePercent   = (fp >= 0 && fp <= 65536) ? ((float)fp / 65536.0f) : 1.0f;
        roadPercent   = (rp >= 0 && rp <= 65536) ? ((float)rp / 65536.0f) : 1.0f;
        mp_loan_count = (MiscHis[64] >= 0 && MiscHis[64] <= MP_MAX_LOANS) ? MiscHis[64] : 0;
        if (MiscHis[65] == 0x4D50) { /* "MP" custom city name signature */
            char nm[32];
            for (int i = 0; i < 15; i++) {
                uint16_t w = (uint16_t)MiscHis[66 + i];
                nm[2 * i]     = (char)(w >> 8);
                nm[2 * i + 1] = (char)(w & 0xFFu);
            }
            nm[30] = '\0';
            if (nm[0] >= 32 && nm[0] < 127) setCityName(nm);
        }
        ScenarioID = 0;
        setSpeed(SimSpeed);
    } else {
        mp_loan_count = 0;
    }

    InitWillStuff();
    if (is_scenario) InitFundingLevel();
    InitSimLoad = 1;
    DoInitialEval = 0;
    DoSimInit();
    mp_scenario_result = 0;
    mp_query_active = 0;
    return 1;
}

void mp_sim_boot(void) {
    memset(&g_sim, 0, sizeof g_sim);
    memset(&g_editor_view, 0, sizeof g_editor_view);
    g_sim.editors = 1;
    g_sim.editor = &g_editor_view;
    g_editor_view.tool_state = roadState;
    CityName = mp_city_name;

    initMapArrays();
    RandomlySeedRand();
    StartingYear = 1900;
    InitFundingLevel();
    CityTax = 7;
    GameLevel = 0;
    autoBulldoze = 1;
    autoBudget = 1;
    autoGo = 1;
    NoDisasters = 0;
    setSpeed(2);

    if (wup_fs_ok()) {
        lfs_mkdir(&fs_lfs, "/save");
        lfs_mkdir(&fs_lfs, SAVE_DIR);
        mp_prefs_load();
    }
    mp_sim_new_city(0);
}

void mp_sim_new_city(int difficulty) {
    DestroyAllSprites();
    ScenarioID = 0;
    mp_loan_count = 0;
    mp_scenario_result = 0;
    mp_query_active = 0;
    setCityName((char *)CITY_PRESETS[city_preset_idx]);
    SetGameLevelFunds((short)difficulty);
    CityTime = 0;
    CityTax = 7;
    InitFundingLevel();
    GenerateMap(RandInt());
    InitWillStuff();
    InitSimLoad = 2;
    DoInitialEval = 0;
    DoSimInit();
    setSpeed(2);
    snprintf(mp_ticker_msg, sizeof mp_ticker_msg,
             "%s creee ! Placez centrale, zones R/C/I et routes au stylet.", mp_city_name);
}

int mp_sim_load_scenario(int snro_id) {
    if (snro_id < 1 || snro_id > MP_NUM_SNROS) return 0;
    const mp_snro_t *sn = &mp_snros[snro_id - 1];
    uint8_t *raw = (uint8_t *)malloc(sn->raw_len);
    if (!raw) return 0;
    unsigned out_len = sn->raw_len;
    if (wup_inflate(raw, &out_len, mp_snro_blob + sn->off, sn->comp_len) != 0) {
        free(raw);
        return 0;
    }

    DestroyAllSprites();
    SetGameLevel(0);
    ScenarioID = (short)snro_id;
    static const int years[8] = { 1900, 1906, 1944, 1965, 1957, 1972, 2010, 2047 };
    static const int funds[8] = { 5000, 20000, 20000, 20000, 20000, 20000, 20000, 20000 };
    CityTime = (QUAD)((years[snro_id - 1] - 1900) * 48 + 2);
    SetFunds(funds[snro_id - 1]);
    CityTax = 7;
    setCityName((char *)sn->title);

    int ok = load_cty_bytes(raw, out_len, 1);
    free(raw);
    if (ok) {
        setSpeed(2);
        snprintf(mp_ticker_msg, sizeof mp_ticker_msg, "%s : %s", sn->title, sn->desc);
    }
    return ok;
}

static void slot_path(int slot, char *out, int sz) {
    if (slot == 0) snprintf(out, (size_t)sz, "%s/autosave.cty", SAVE_DIR);
    else           snprintf(out, (size_t)sz, "%s/slot%d.cty", SAVE_DIR, slot);
}

int mp_sim_save_slot(int slot) {
    if (!wup_fs_ok() || slot < 0 || slot > MP_SAVE_SLOTS) return 0;
    uint8_t *buf = (uint8_t *)malloc(27120u);
    if (!buf) return 0;

    write_mischis_long(50, (int32_t)TotalFunds);
    write_mischis_long(8,  (int32_t)CityTime);
    MiscHis[52] = autoBulldoze;
    MiscHis[53] = autoBudget;
    MiscHis[54] = autoGo;
    MiscHis[55] = UserSoundOn;
    MiscHis[56] = CityTax;
    MiscHis[57] = SimMetaSpeed;
    write_mischis_long(58, (int32_t)(policePercent * 65536.0f));
    write_mischis_long(60, (int32_t)(firePercent * 65536.0f));
    write_mischis_long(62, (int32_t)(roadPercent * 65536.0f));
    MiscHis[64] = (short)mp_loan_count;
    MiscHis[65] = 0x4D50; /* "MP" signature for embedded city name */
    for (int i = 0; i < 15; i++) {
        uint8_t c0 = (uint8_t)mp_city_name[2 * i];
        uint8_t c1 = c0 ? (uint8_t)mp_city_name[2 * i + 1] : 0;
        MiscHis[66 + i] = (short)(((uint16_t)c0 << 8) | c1);
    }

    uint8_t *p = buf;
    pack_be_shorts(ResHis, p, HISTLEN / 2);       p += HISTLEN;
    pack_be_shorts(ComHis, p, HISTLEN / 2);       p += HISTLEN;
    pack_be_shorts(IndHis, p, HISTLEN / 2);       p += HISTLEN;
    pack_be_shorts(CrimeHis, p, HISTLEN / 2);     p += HISTLEN;
    pack_be_shorts(PollutionHis, p, HISTLEN / 2); p += HISTLEN;
    pack_be_shorts(MoneyHis, p, HISTLEN / 2);     p += HISTLEN;
    pack_be_shorts(MiscHis, p, MISCHISTLEN / 2);  p += MISCHISTLEN;
    pack_be_shorts(&Map[0][0], p, WORLD_X * WORLD_Y);

    char path[64];
    slot_path(slot, path, (int)sizeof path);
    lfs_file_t f;
    int ok = 0;
    if (lfs_file_open(&fs_lfs, &f, path, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC) == 0) {
        ok = (lfs_file_write(&fs_lfs, &f, buf, 27120u) == 27120);
        lfs_file_close(&fs_lfs, &f);
    }
    free(buf);
    if (ok) {
        if (slot == 0) {
            snprintf(mp_ticker_msg, sizeof mp_ticker_msg, "Sauvegarde automatique effectuee (%s).", mp_city_name);
        } else {
            snprintf(mp_ticker_msg, sizeof mp_ticker_msg, "%s sauvegardee dans l emplacement %d !", mp_city_name, slot);
            mp_audio_play_chime(1);
        }
    } else if (slot != 0) {
        snprintf(mp_ticker_msg, sizeof mp_ticker_msg, "Echec sauvegarde emplacement %d.", slot);
        mp_audio_play("uhuh");
    }
    return ok;
}

int mp_sim_load_slot(int slot) {
    if (!wup_fs_ok() || slot < 0 || slot > MP_SAVE_SLOTS) return 0;
    char path[64];
    slot_path(slot, path, (int)sizeof path);
    lfs_file_t f;
    if (lfs_file_open(&fs_lfs, &f, path, LFS_O_RDONLY) != 0) return 0;
    uint8_t *buf = (uint8_t *)malloc(27120u);
    if (!buf) { lfs_file_close(&fs_lfs, &f); return 0; }
    int n = (int)lfs_file_read(&fs_lfs, &f, buf, 27120u);
    lfs_file_close(&fs_lfs, &f);

    int ok = 0;
    if (n == 27120) {
        DestroyAllSprites();
        char cname[32];
        if (slot == 0) snprintf(cname, sizeof cname, "Auto-Save");
        else           snprintf(cname, sizeof cname, "Ville #%d", slot);
        setCityName(cname);
        ok = load_cty_bytes(buf, 27120u, 0);
    }
    free(buf);
    if (ok) {
        snprintf(mp_ticker_msg, sizeof mp_ticker_msg, "%s chargee !", mp_city_name);
        mp_audio_play_chime(1);
    }
    return ok;
}

int mp_sim_delete_slot(int slot) {
    if (!wup_fs_ok() || slot < 0 || slot > MP_SAVE_SLOTS) return 0;
    char path[64];
    slot_path(slot, path, (int)sizeof path);
    return (lfs_remove(&fs_lfs, path) == 0) ? 1 : 0;
}

int mp_sim_slot_exists(int slot, char *info_out, int info_sz) {
    if (!wup_fs_ok() || slot < 0 || slot > MP_SAVE_SLOTS) return 0;
    char path[64];
    slot_path(slot, path, (int)sizeof path);
    struct lfs_info st;
    if (lfs_stat(&fs_lfs, path, &st) != 0 || st.size != 27120) return 0;
    if (info_out && info_sz > 0) {
        lfs_file_t f;
        if (lfs_file_open(&fs_lfs, &f, path, LFS_O_RDONLY) == 0) {
            uint8_t mh[MISCHISTLEN];
            lfs_file_seek(&fs_lfs, &f, HISTLEN * 6, LFS_SEEK_SET);
            if (lfs_file_read(&fs_lfs, &f, mh, MISCHISTLEN) == MISCHISTLEN) {
                short tmp[MISCHISTLEN / 2];
                unpack_be_shorts(mh, tmp, MISCHISTLEN / 2);
                int32_t ct = (int32_t)(((uint32_t)(uint16_t)tmp[8] << 16) | (uint16_t)tmp[9]);
                int32_t fn = (int32_t)(((uint32_t)(uint16_t)tmp[50] << 16) | (uint16_t)tmp[51]);
                int yr = 1900 + (int)(ct / 48);
                int lc = (tmp[64] >= 0 && tmp[64] <= MP_MAX_LOANS) ? tmp[64] : 0;
                char nm[32] = "";
                if (tmp[65] == 0x4D50) {
                    for (int i = 0; i < 15; i++) {
                        uint16_t w = (uint16_t)tmp[66 + i];
                        nm[2 * i] = (char)(w >> 8);
                        nm[2 * i + 1] = (char)(w & 0xFFu);
                    }
                    nm[30] = '\0';
                }
                if (nm[0] >= 32 && nm[0] < 127) {
                    if (lc > 0) snprintf(info_out, (size_t)info_sz, "%s | %d | $%ld | %d pret", nm, yr, (long)fn, lc);
                    else        snprintf(info_out, (size_t)info_sz, "%s | An %d | $%ld", nm, yr, (long)fn);
                } else {
                    snprintf(info_out, (size_t)info_sz, "Annee %d  |  $%ld", yr, (long)fn);
                }
            } else {
                snprintf(info_out, (size_t)info_sz, "Sauvegarde presente");
            }
            lfs_file_close(&fs_lfs, &f);
        }
    }
    return 1;
}
