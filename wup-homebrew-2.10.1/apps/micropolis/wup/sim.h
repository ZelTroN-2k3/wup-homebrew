/* sim.h: Clean zero-X11 / zero-Tcl header for Micropolis on Wii U GamePad (libwup). */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <sys/time.h>

#include "mac.h"
#include "macros.h"

#define ckalloc(n) malloc((size_t)(n))
#define ckfree(p)  free(p)
#define Tk_PathName(w) "editor"

#define TRUE  1
#define FALSE 0

#define SimWidth  120
#define SimHeight 100
#define WORLD_X   SimWidth
#define WORLD_Y   SimHeight
#define HWLDX     (SimWidth >> 1)
#define HWLDY     (SimHeight >> 1)
#define QWX       (SimWidth >> 2)
#define QWY       (SimHeight >> 2)
#define SmX       (SimWidth >> 3)
#define SmY       ((SimHeight + 7) >> 3)

#define EDITOR_W  (WORLD_X * 16)
#define EDITOR_H  (WORLD_Y * 16)
#define MAP_W     (WORLD_X * 3)
#define MAP_H     (WORLD_Y * 3)

#define NIL   0
#define HORIZ 1
#define VERT  0

#define PROBNUM     10
#define HISTLEN     480
#define MISCHISTLEN 240

#define POWERMAPROW ((WORLD_X + 15) / 16)
#define POWERMAPLEN 1700
#define POWERWORD(x, y) (((x) >> 4) + ((y) << 3))
#define SETPOWERBIT(x, y) PowerMap[POWERWORD((x), (y))] |= 1 << ((x) & 15)
#define PWRMAPSIZE (POWERMAPROW * WORLD_Y)
#define PWRSTKSIZE ((WORLD_X * WORLD_Y) / 4)

#define ALMAP 0
#define REMAP 1
#define COMAP 2
#define INMAP 3
#define PRMAP 4
#define RDMAP 5
#define PDMAP 6
#define RGMAP 7
#define TDMAP 8
#define PLMAP 9
#define CRMAP 10
#define LVMAP 11
#define FIMAP 12
#define POMAP 13
#define DYMAP 14
#define NMAPS 15

#define VALVERATE  2
#define CENSUSRATE 4
#define TAXFREQ    48

#define COLOR_WHITE      0
#define COLOR_YELLOW     1
#define COLOR_ORANGE     2
#define COLOR_RED        3
#define COLOR_DARKRED    4
#define COLOR_DARKBLUE   5
#define COLOR_LIGHTBLUE  6
#define COLOR_BROWN      7
#define COLOR_LIGHTGREEN 8
#define COLOR_DARKGREEN  9
#define COLOR_OLIVE      10
#define COLOR_LIGHTBROWN 11
#define COLOR_LIGHTGRAY  12
#define COLOR_MEDIUMGRAY 13
#define COLOR_DARKGRAY   14
#define COLOR_BLACK      15

#define PWRBIT  32768
#define CONDBIT 16384
#define BURNBIT 8192
#define BULLBIT 4096
#define ANIMBIT 2048
#define ZONEBIT 1024
#define ALLBITS 64512
#define LOMASK  1023

#define BLBNBIT   (BULLBIT + BURNBIT)
#define BLBNCNBIT (BULLBIT + BURNBIT + CONDBIT)
#define BNCNBIT   (BURNBIT + CONDBIT)

#define TRA 1
#define COP 2
#define AIR 3
#define SHI 4
#define GOD 5
#define TOR 6
#define EXP 7
#define BUS 8
#define OBJN 9

#define RES_HIST       0
#define COM_HIST       1
#define IND_HIST       2
#define MONEY_HIST     3
#define CRIME_HIST     4
#define POLLUTION_HIST 5
#define HISTORIES      6
#define ALL_HISTORIES  ((1 << HISTORIES) - 1)

/* Tile IDs */
#define DIRT          0
#define RIVER         2
#define REDGE         3
#define CHANNEL       4
#define FIRSTRIVEDGE  5
#define LASTRIVEDGE   20
#define TREEBASE      21
#define LASTTREE      36
#define WOODS         37
#define UNUSED_TRASH1 38
#define UNUSED_TRASH2 39
#define WOODS2        40
#define WOODS3        41
#define WOODS4        42
#define WOODS5        43
#define RUBBLE        44
#define LASTRUBBLE    47
#define FLOOD         48
#define LASTFLOOD     51
#define RADTILE       52
#define UNUSED_TRASH3 53
#define UNUSED_TRASH4 54
#define UNUSED_TRASH5 55
#define FIRE          56
#define FIREBASE      56
#define LASTFIRE      63
#define ROADBASE      64
#define HBRIDGE       64
#define VBRIDGE       65
#define ROADS         66
#define INTERSECTION  76
#define HROADPOWER    77
#define VROADPOWER    78
#define BRWH          79
#define LTRFBASE      80
#define BRWV          95
#define BRWXXX1       111
#define BRWXXX2       127
#define BRWXXX3       143
#define HTRFBASE      144
#define BRWXXX4       159
#define BRWXXX5       175
#define BRWXXX6       191
#define LASTROAD      206
#define BRWXXX7       207
#define POWERBASE     208
#define HPOWER        208
#define VPOWER        209
#define LHPOWER       210
#define LVPOWER       211
#define RAILHPOWERV   221
#define RAILVPOWERH   222
#define LASTPOWER     222
#define UNUSED_TRASH6 223
#define RAILBASE      224
#define HRAIL         224
#define VRAIL         225
#define LHRAIL        226
#define LVRAIL        227
#define HRAILROAD     237
#define VRAILROAD     238
#define LASTRAIL      238
#define ROADVPOWERH   239
#define RESBASE       240
#define FREEZ         244
#define HOUSE         249
#define LHTHR         249
#define HHTHR         260
#define RZB           265
#define HOSPITAL      409
#define CHURCH        418
#define COMBASE       423
#define COMCLR        427
#define CZB           436
#define INDBASE       612
#define INDCLR        616
#define LASTIND       620
#define IND1          621
#define IZB           625
#define IND2          641
#define IND3          644
#define IND4          649
#define IND5          650
#define IND6          676
#define IND7          677
#define IND8          686
#define IND9          689
#define PORTBASE      693
#define PORT          698
#define LASTPORT      708
#define AIRPORTBASE   709
#define RADAR         711
#define AIRPORT       716
#define COALBASE      745
#define POWERPLANT    750
#define LASTPOWERPLANT 760
#define FIRESTBASE    761
#define FIRESTATION   765
#define POLICESTBASE  770
#define POLICESTATION 774
#define STADIUMBASE   779
#define STADIUM       784
#define FULLSTADIUM   800
#define NUCLEARBASE   811
#define NUCLEAR       816
#define LASTZONE      826
#define LIGHTNINGBOLT 827
#define HBRDG0        828
#define HBRDG1        829
#define HBRDG2        830
#define HBRDG3        831
#define RADAR0        832
#define RADAR1        833
#define RADAR2        834
#define RADAR3        835
#define RADAR4        836
#define RADAR5        837
#define RADAR6        838
#define RADAR7        839
#define FOUNTAIN      840
#define INDBASE2      844
#define TELEBASE      844
#define TELELAST      851
#define SMOKEBASE     852
#define TINYEXP       860
#define SOMETINYEXP   864
#define LASTTINYEXP   867
#define COALSMOKE1    916
#define COALSMOKE2    920
#define COALSMOKE3    924
#define COALSMOKE4    928
#define FOOTBALLGAME1 932
#define FOOTBALLGAME2 940
#define VBRDG0        948
#define VBRDG1        949
#define VBRDG2        950
#define VBRDG3        951
#define TILE_COUNT    960

/* Tool states */
#define residentialState 0
#define commercialState  1
#define industrialState  2
#define fireState        3
#define queryState       4
#define policeState      5
#define wireState        6
#define dozeState        7
#define rrState          8
#define roadState        9
#define chalkState       10
#define eraserState      11
#define stadiumState     12
#define parkState        13
#define seaportState     14
#define powerState       15
#define nuclearState     16
#define airportState     17
#define networkState     18
#define firstState       residentialState
#define lastState        networkState

/* Minimal SimView / SimSprite / Sim structures */
typedef struct XPoint { short x, y; } XPoint;
typedef struct Ink {
    struct Ink *next;
    int x, y, color, length, maxlength;
    XPoint *points;
    int left, top, right, bottom, last_x, last_y;
} Ink;

typedef struct SimSprite {
    struct SimSprite *next;
    char *name;
    int type;
    int frame;
    int x, y;
    int width, height;
    int x_offset, y_offset;
    int x_hot, y_hot;
    int orig_x, orig_y;
    int dest_x, dest_y;
    int count, sound_count;
    int dir, new_dir;
    int step, flag, control;
    int turn, accel, speed;
} SimSprite;

typedef struct SimView {
    struct SimView *next;
    char *title;
    short map_state;
    int tool_showing;
    int tool_mode;
    short tool_x, tool_y;
    short tool_x_const, tool_y_const;
    short tool_state;
    short tool_state_save;
    short super_user;
    short show_me;
    int last_x, last_y;
    char *track_info;
    void *tkwin;
    unsigned long tool_event_time, tool_last_event_time;
    int tile_x, tile_y, screen_x, screen_y;
    int w_width, w_height;
    int pan_x, pan_y;
    int overlay_mode;
    int skip;
    int invalid;
    struct SimSprite *follow;
} SimView;

typedef struct Sim {
    int editors;
    SimView *editor;
    int maps;
    SimView *map;
    int sprites;
    SimSprite *sprite;
    Ink *overlay;
} Sim;

/* Engine Globals */
extern short *Map[WORLD_X];
extern Byte *PopDensity[HWLDX];
extern Byte *TrfDensity[HWLDX];
extern Byte *PollutionMem[HWLDX];
extern Byte *LandValueMem[HWLDX];
extern Byte *CrimeMem[HWLDX];
extern Byte *tem[HWLDX];
extern Byte *tem2[HWLDX];
extern Byte *TerrainMem[QWX];
extern Byte *Qtem[QWX];
extern short RateOGMem[SmX][SmY];
extern short FireStMap[SmX][SmY];
extern short PoliceMap[SmX][SmY];
extern short PoliceMapEffect[SmX][SmY];
extern short ComRate[SmX][SmY];
extern short FireRate[SmX][SmY];
extern short STem[SmX][SmY];
extern short SMapX, SMapY;
extern short CChr, CChr9;
extern short RoadTotal, RailTotal, FirePop;
extern short ResPop, ComPop, IndPop, TotalPop, LastTotalPop;
extern short ResZPop, ComZPop, IndZPop, TotalZPop;
extern short HospPop, ChurchPop, StadiumPop;
extern short PolicePop, FireStPop;
extern short CoalPop, NuclearPop, PortPop, APortPop;
extern short NeedHosp, NeedChurch;
extern short CrimeAverage, PolluteAverage, LVAverage;
extern char *CityName;
extern char *CityFileName;
extern short StartingYear;
extern QUAD CityTime;
extern QUAD LastCityTime, LastCityMonth, LastCityYear, LastFunds;
extern QUAD LastR, LastC, LastI;
extern short GameLevel;
extern short Cycle;
extern short ScenarioID;
extern short ShakeNow;
extern int DoOverlay;

extern short *ResHis, ResHisMax;
extern short *ComHis, ComHisMax;
extern short *IndHis, IndHisMax;
extern short *MoneyHis, *CrimeHis, *PollutionHis, *MiscHis;
extern short *PowerMap;

extern float roadPercent, policePercent, firePercent;
extern QUAD RoadSpend, PoliceSpend, FireSpend;
extern QUAD roadMaxValue, policeMaxValue, fireMaxValue;
extern QUAD TaxFund, RoadFund, PoliceFund, FireFund;
extern short RoadEffect, PoliceEffect, FireEffect;
extern short TaxFlag, CityTax;
extern QUAD TotalFunds;

extern QUAD CostOf[];
#define costOf CostOf
extern short flagBlink;
extern short aniTile[];
extern int TilesAnimated, DoAnimation, DoMessages, DoNotices;

extern short MesX, MesY, MesNum, MessagePort;
extern QUAD LastMesTime;

extern short SimSpeed, SimMetaSpeed;
extern short NoDisasters, autoBulldoze, autoBudget, autoGo, UserSoundOn;
extern short DisasterEvent, DisasterWait;
extern short ResCap, ComCap, IndCap;
extern short RValve, CValve, IValve;
extern short PwrdZCnt, unPwrdZCnt;

extern short CityScore, deltaCityScore, ScoreType, ScoreWait, CityClass;
extern short PolMaxX, PolMaxY;
extern int PowerStackNum;
extern short TrafficAverage;
extern short PosStackN;
extern short SMapXStack[], SMapYStack[];
extern short Zsource;
extern short HaveLastMessage;
extern short PdestX, PdestY, CdestX, CdestY;
extern int absDist;
extern short CopFltCnt, GodCnt, GdestX, GdestY, GorgX, GorgY, GodControl, CopControl;
extern short TrafMaxX, TrafMaxY, CrimeMaxX, CrimeMaxY;
extern short FloodX, FloodY, CrashX, CrashY, CCx, CCy;
extern QUAD CityPop, deltaCityPop;
extern short CityYes, CityNo;
extern short ProblemTable[PROBNUM], ProblemVotes[PROBNUM], ProblemOrder[4];
extern QUAD CityAssValue;

extern short InitSimLoad, DoInitialEval;
extern Sim *sim;
extern int sim_paused, sim_paused_speed, sim_skips, sim_skip;
extern int OverRide, PendingTool, PendingX, PendingY, UpdateDelayed;
extern int Expensive, Players, Votes, WireMode, MultiPlayerMode, SugarMode;
extern int BobHeight, DynamicData[32];
extern int TreeLevel, LakeLevel, CurveLevel, CreateIsland;
extern short Dozing;
extern short toolSize[];
extern short toolOffset[];
extern short NewMap, NewMapFlags[NMAPS], NewGraph, ValveFlag;
extern short MustUpdateFunds, MustUpdateOptions, CensusChanged, EvalChanged;
extern short MeltX, MeltY;
extern short Graph10Max, Graph120Max;
extern short Res2HisMax, Com2HisMax, Ind2HisMax;
extern unsigned char *History10[HISTORIES], *History120[HISTORIES];
extern struct timeval start_time;

/* Engine functions (K&R C defs in src return int unless explicitly typed) */
extern short Rand(short range);
extern short RandInt(void);
extern SimSprite *GetSprite();
extern SimSprite *MakeSprite();
extern SimSprite *MakeNewSprite();
extern int do_tool(SimView *view, short state, short x, short y, short first);
extern void MakeSoundOn(SimView *view, const char *channel, const char *id);
extern int setSpeed(short speed);
extern int setSkips(int skips);
extern int SetGameLevel(short level);
extern int SetGameLevelFunds(short level);
extern int initMapArrays(void);
extern int InitWillStuff();
extern int DoSimInit();
extern int SimFrame();
extern int GenerateMap();
extern int MoveObjects();
extern int DestroyAllSprites();
extern int MakeFire();
extern int MakeFlood();
extern int MakeMeltdown();
extern int MakeEarthquake();
extern int MakeMonster();
extern int MakeTornado();
extern int SendMes();
extern int UpdateFundEffects();
extern void Spend(int dollars);
extern void SetFunds(int dollars);
extern void UpdateFunds(void);
extern void UpdateBudget(void);
extern void InitFundingLevel(void);
extern void DoBudget(void);
extern void DoBudgetFromMenu(void);
extern void UpdateBudgetWindow(void);
extern void ChangeCensus(void);
extern void ChangeEval(void);
extern void InvalidateMaps(void);
extern void InvalidateEditors(void);
extern void ActuallyUpdateGraphs(void);
extern void Kick(void);
extern void Eval(const char *cmd);
extern void MakeSound(const char *channel, const char *id);
extern void GetIndString(char *str, int id, short num);
extern void setCityName(char *name);
extern void setAnyCityName(char *name);
extern void DoSetMapState(SimView *view, short state);
extern void RedrawMaps(void);
extern void RedrawEditors(void);
extern void DoEarthQuake(void);
extern void DoScoreCard(void);
extern Ink *NewInk(void);
extern void StartInk(Ink *ink, int x, int y);
extern void AddInk(Ink *ink, int x, int y);
extern void FreeInk(Ink *ink);
extern void ViewToPixelCoords(SimView *view, int x, int y, int *ox, int *oy);
extern void ViewToTileCoords(SimView *view, int x, int y, int *ox, int *oy);
extern void DropFireBombs(void);
extern void InitGame(void);
