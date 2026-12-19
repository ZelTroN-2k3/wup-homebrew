// DEFS_BS6.H

#ifndef _DEFS_BS6_H_
#define _DEFS_BS6_H_


#define NUM_EPISODES            6
#define MAPS_PER_EPISODE        15
#define MAPS_WITH_STATS         9

#define IS_SECRET_LEVEL(x)      ((!x) || (x) > 9)
#define START_LEVEL             1

#define GR_DAMAGE               (20 + (US_RndT() & 0x3f))
#define DAMAGEDIV               4

#define SHOOT_SHADING           4

#define VERSION_TEXT_COLOR      0x82
#define VERSION_TEXT_BKCOLOR    0x00
#define BORDER_HI_COLOR         0x86
#define BORDER_MED_COLOR	    0x83
#define BORDER_LO_COLOR		    0x81

#define MenuFadeOut()           VW_FadePaletteOut(0,255,43,0,0,10)

#define MAX_RADAR_ENERGY        0

#define TOV_X                   14
#define TOV_Y                   71

#define TITLE_LOOP_MUSIC        GOLDA_MUS
#define MENUSONG                MEETINGA_MUS
#define ROSTER_MUS              LEVELA_MUS
#define TEXTSONG                RUMBAA_MUS
#define VICTORY_MUS             THEME_MUS

enum keytypes
{
    kt_none = -1,
    kt_red,
    kt_yellow,
    kt_green,
    kt_blue,
    kt_gold,

    NUMKEYS,
};

//
// NOTE: When adding bonus objects, make sure that they are added at
// ----- the bottom of the list or that BonusMsg[] is correctly updated
//
enum stattypes
{
    dressing,

    bo_red_key,
    bo_yellow_key,
    bo_green_key,
    bo_blue_key,
    bo_gold_key,
    bo_clip,
    bo_clip2,
    bo_pistol,
    bo_burst_rifle,
    bo_ion_cannon,
    bo_grenade,

    // START of Bonus Health Ordered list

    bo_fullheal,
    bo_firstaid,
    bo_ham,
    bo_chicken,
    bo_sandwich,
    bo_candybar,
    bo_water,
    bo_water_puddle,

    // END of ordered ...

    bo_money_bag,
    bo_loot,

    bo_gold1,
    bo_gold2,
    bo_gold3,

    bo_gold,
    bo_bonus,

    bo_plainvent,
    bo_bloodvent,
    bo_watervent,

    bo_coin,
    bo_coin5,

    bo_nothing,

    block,

    NUMSTATTYPES
};

enum objclasstype
{
    nothing,
    playerobj,
    inertobj,
    fixup_inertobj,
    deadobj,

    //
    // Start of ordered list for ActorInfoMsg[] for attacking actor REBA messages
    //
    rentacopobj,
    hang_terrotobj,
    gen_scientistobj,
    podobj,
    electroobj,
    electrosphereobj,
    proguardobj,
    genetic_guardobj,
    mutant_human1obj,
    mutant_human2obj,
    lcan_wait_alienobj,
    lcan_alienobj,
    scan_wait_alienobj,
    scan_alienobj,
    gurney_waitobj,
    gurneyobj,
    liquidobj,
    swatobj,
    goldsternobj,
    volatiletransportobj,
    floatingbombobj,
    vital_defenseobj,

    spider_mutantobj,
    breather_beastobj,
    cyborg_warriorobj,
    reptilian_warriorobj,
    acid_dragonobj,
    mech_guardianobj,

    blakeobj,

    crate1obj,
    crate2obj,
    crate3obj,

    green_oozeobj,
    black_oozeobj,
    podeggobj,

    SPACER1_OBJ,

    electroshotobj,   // NON-HITPOINT objects
    post_barrierobj,
    arc_barrierobj,

    security_lightobj,
    explosionobj,
    steamgrateobj,
    steampipeobj,

    liquidshotobj,

    lcanshotobj,
    podshotobj,
    scanshotobj,
    dogshotobj,
    mut_hum1shotobj,

    ventdripobj,
    playerspshotobj,
    flickerlightobj,

    grenadeobj,

    spider_mutantshotobj,
    breather_beastshotobj,
    cyborg_warriorshotobj,
    reptilian_warriorshotobj,
    acid_dragonshotobj,
    mech_guardianshotobj,

    NUMOBJCLASSES
};

enum enemytypes
{
    en_rentacop,    // Actors with hitpoints (normal actors)
    en_hang_terrot,
    en_gen_scientist,
    en_pod,
    en_electro_alien,
    en_electrosphere,
    en_proguard,
    en_genetic_guard,
    en_mutant_human1,
    en_mutant_human2,
    en_lcan_wait_alien,
    en_lcan_alien,
    en_scan_wait_alien,
    en_scan_alien,
    en_gurney_wait,
    en_gurney,
    en_liquid,
    en_swat,
    en_goldstern,
    en_volatiletransport,
    en_floatingbomb,
    en_vital_defense,

    en_spider_mutant,
    en_breather_beast,
    en_cyborg_warrior,
    en_reptilian_warrior,
    en_acid_dragon,
    en_mech_guardian,

    en_blake,

    en_crate1,
    en_crate2,
    en_crate3,

    en_green_ooze,
    en_black_ooze,
    en_podegg,

    NUMHITENEMIES,

    en_electro_shot,   // Actors WITHOUT hitpoints (abnormal actors?)
    en_post_barrier,
    en_arc_barrier,

    en_security_light,
    en_explosion,
    en_steamgrate,
    en_steampipe,

    en_liquidshot,

    en_lcanshot,
    en_podshot,
    en_scanshot,
    en_dogshot,
    en_mut_hum1shot,

    en_ventdrip,
    en_playerspshotobj,
    en_flickerlight,

    en_vertsphere,    // Actor types only used for spawning.
    en_horzsphere,
    en_diagsphere,
    en_bloodvent,
    en_watervent,

    NUMENEMIES
};

enum weapontypes
{
    wp_autocharge,
    wp_pistol,
    wp_burst_rifle,
    wp_ion_cannon,
    wp_grenade,

    NUMWEAPONS,
};

//
// KS: These types are exclusive to Planet Strike, we just
// define them here for Aliens of Gold so the code still
// compiles. Don't modify unless you know what you're doing!
//
enum dummytypes
{
    bo_bfg_cannon = NUMSTATTYPES + 1,
    bo_plasma_detonator,
    bo_automapper1,

    gold_morphobj = NUMOBJCLASSES + 1,
    rotating_cubeobj,
    final_boss1obj,
    final_boss2obj,
    final_boss3obj,
    final_boss4obj,
    green2_oozeobj,
    black2_oozeobj,
    morphing_spider_mutantobj,
    morphing_reptilian_warriorobj,
    morphing_mutanthuman2obj,
    vpost_barrierobj,
    vspike_barrierobj,
    goldmorphshotobj,
    plasma_detonatorobj,
    plasma_detonator_reserveobj,
    bfg_shotobj,
    bfg_explosionobj,
    pd_explosionobj,
    final_boss2shotobj,
    final_boss4shotobj,
    doorexplodeobj,
    gr_explosionobj,
    gold_morphingobj,

    en_gold_morph = NUMENEMIES + 1,
    en_rotating_cube,
    en_final_boss1,
    en_final_boss2,
    en_final_boss3,
    en_final_boss4,
    en_green2_ooze,
    en_black2_ooze,
    en_morphing_spider_mutant,
    en_morphing_reptilian_warrior,
    en_morphing_mutanthuman2,
    en_vpost_barrier,
    en_vspike_barrier,
    en_goldmorphshot,
    en_plasma_detonator,
    en_plasma_detonator_reserve,

    wp_bfg_cannon = NUMWEAPONS + 1,
};

#endif
