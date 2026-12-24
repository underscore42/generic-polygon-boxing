/* main.c - KNS : GPB (Generic Polygon Boxing) for the Neo Geo Pocket Color
 * Studio So Not Kansai
 *
 * Side-on boxing with blocky polygon boxers. The polygons were rendered on
 * the PC (tools/mkboxer.py); here every boxer frame is 24 sprite tiles copied
 * into a double buffer when the frame changes, so the game runs at 60 fps.
 *
 * Controls (facing right; mirrored when you face left):
 *   A          jab                B          hook
 *   Up + B     uppercut           Down       duck
 *   Right      step in            Left       step back / block while he punches
 *   A + B      power punch, when the power bar is full
 *   A or B     on the canvas: mash to get up
 *   Option     leave the gym
 *
 * FIGHT: a four-bout open-weight knockout tournament. Each opponent has a
 * body, a style and a signature punch with a tell: he flashes and holds his
 * wind-up. Dodge or block it and he's left wide open.
 * TRAIN: you and a heavy bag.
 * Pick a weight class, a skin tone and a shorts colour before you start.
 * A referee counts the knockdowns and a ring card girl brings in each round.
 */

#define CARTHDR_IMPL
#include "carthdr.h"
#include "ngpc.h"
#include "library.h"
#include "gpb_data.h"
#include "sound.h"

#define TRAM      ((u16 *)0xA000)
#define MAP1      ((u16 *)0x9000)
#define MAP2      ((u16 *)0x9800)
#define SPAL      ((u16 *)0x8200)
#define PAL1      ((u16 *)0x8280)
#define PAL2      ((u16 *)0x8300)
#define R_BGPAL   (*(u16 *)0x83E0)
#define R_BGCTL   (*(volatile u8 *)0x8118)
#define SPR_RAM   ((u8 *)0x8800)
#define SPR_PALR  ((u8 *)0x8C00)

/* tile RAM layout: everything below 256 */
#define UI_BASE   1
#define FX_BASE   96
#define BUF_BASE  104          /* 2 boxers x 2 buffers x BOX_POOL tiles (22: 104..191) */
#define FIG_BUF   200          /* referee / card girl: 2 buffers x 13 tiles = 200..225 */

/* sprites */
/* lower sprite numbers are drawn in front: spark, then the referee or card girl,
   then you, then him, then the shadows at the back */
#define SPR_SPARK     0
#define SPR_FIG       1                         /* the referee or the card girl, up to 13 sprites */
#define SPR_TUTU      14                        /* two sprites: the Konami code */
#define SPR_BOXER(i)  ((u8)(16 + (i) * BOX_POOL))  /* only a frame's non-empty tiles use sprites */
#define SPR_SHADOW    ((u8)(16 + BOX_POOL * 2))   /* 4 shadows: 16 + 44 + 4 = all 64 */

#define DOWN_REACH 26          /* how far a knocked-down boxer reaches behind his hips */
#define FEET      128          /* screen y of the boxers' feet */
#define RING_L    16
#define RING_R    144
#define CLOSE     16           /* boxers can't get closer than this */
#define ROUND_SECS 60
#define N_ROUNDS  3
#define N_OPP     4

/* boxer states */
#define S_IDLE    0
#define S_STEP    1
#define S_PUNCH   2
#define S_BLOCK   3
#define S_DUCK    4
#define S_HIT     5
#define S_DOWN    6
#define S_GETUP   7
#define S_WIN     8
#define S_LOSE    9
#define S_DAZED   10

/* punches */
#define P_JAB     0
#define P_HOOK    1
#define P_UPPER   2
#define P_SIG     3            /* the opponent's signature punch */
#define P_POWER   4            /* your power punch */

/* game modes */
#define G_TITLE   0
#define G_SELECT  1
#define G_LADDER  2
#define G_FIGHT   3
#define G_BREAK   4
#define G_RESULT  5
#define G_MENU    6
#define G_GYM     7

/* the referee */
#define RF_OFF    0
#define RF_IN     1
#define RF_COUNT  2
#define RF_BOX    3
#define RF_OUT    4
#define RF_WAVE   5

typedef struct {
    s16 x;              /* hip, screen pixels */
    s16 sub;            /* sub-pixel position, 1/16 px */
    s8  dir;            /* 1 = faces right, -1 = faces left */
    u8  state, anim, fr, t, punch, hit_done;
    u8  hp, hpmax, sta, kd, power, speed;
    u8  buf, cpu, tone, team, bld, col;
    u8  meter;          /* power bar, 0..100 (you) */
    u8  sig_hit, sig_cd, daze;
    u16 shown;          /* frame index on screen, 0xFFFF = none */
    u16 stun;
    /* AI */
    u8  ai_t, ai_hold;
    /* knockdown */
    u8  count, mash, getup_at;
    u16 count_t;
    /* scoring */
    u16 dmg_round, landed;
} BOXER;

static BOXER bx[2];
static u8 mode, round_no, opp, wclass, tone_sel, col_sel, msg_t, spark_t, result, bell_t;
static u8 menu_sel, sel_row;
static u8 bell_n, bell_gap, bell_clang;   /* dings still to ring, frames to the next */
static void ring_bell(u8 n) { bell_n = n; bell_gap = 0; }
static void bell_tick(void) {
    /* one new effect per frame, so the clang goes the frame after the tone */
    if (bell_clang) { sfx(SFX_BELL2); bell_clang = 0; }
    if (bell_gap) { bell_gap--; return; }
    if (bell_n) { sfx(SFX_BELL); bell_clang = 1; bell_n--; bell_gap = 14; }
}
static u8 sec_left;
static u16 sec_t, mode_tk;
static s16 spark_x, spark_y;
static u16 rnd;
static u8 pad, prev, press;
static u8 char_tile[64];
static u16 score_r[2];

/* weight classes: health, power (/20), speed (hold x /4), step (1/16 px) */
/* per build: LIGHT, MIDDLE, HEAVY (you can pick these), TALL, STOCKY (opponents only) */
static const u8 W_HP[N_BUILDS]    = { 80, 100, 130, 100, 125 };
static const u8 W_POWER[N_BUILDS] = { 16, 20, 27, 20, 25 };
static const u8 W_SPEED[N_BUILDS] = { 3, 4, 5, 4, 5 };
static const u8 W_STEP[N_BUILDS]  = { 22, 16, 12, 17, 13 };
static const char * const W_NAME[3] = { "LIGHTWEIGHT", "MIDDLEWEIGHT", "HEAVYWEIGHT" };

/* punches: damage, stamina cost, animation (the signature's come from its owner) */
static const u8 P_DMG[5]  = { 4, 9, 14, 0, 30 };
static const u8 P_COST[5] = { 3, 6, 9, 10, 0 };
static const u8 P_ANIM[5] = { A_JAB, A_HOOK, A_UPPER, A_JAB, A_POWER };
static const u8 P_SWING[5] = { 40, 80, 56, 80, 180 };   /* how hard each one swings the heavy bag */

/* shorts and gloves */
#define N_COLS 7
#define C_PINK 7               /* not on the menu: the Konami code's tutu */
static const u16 COL[N_COLS + 1]     = { 0x022F, 0x0F52, 0x02A2, 0x00BF, 0x0A39, 0x0333, 0x0DDD, 0x0B9F };
static const u16 COL_HUD[N_COLS + 1] = { 0x033F, 0x0F63, 0x03C3, 0x00DF, 0x0C4B, 0x0888, 0x0EEE, 0x0CAF };
static const char * const COL_NAME[N_COLS + 1] = { "RED", "BLUE", "GREEN", "GOLD", "PURPLE", "BLACK", "WHITE", "PINK TUTU" };
static u8 tutu, konami_k;
static const u8 KONAMI[10] = { J_UP, J_UP, J_DOWN, J_DOWN, J_LEFT, J_RIGHT, J_LEFT, J_RIGHT, J_B, J_A };

/* the ladder: name, style line, skin tone, AI: preferred range, attack
   chance (/256 per decision), jab/hook/upper weights, block and duck
   chance when you punch, reaction delay (frames) */
static const char * const STAGE[N_OPP] = { "ROUND OF 16", "QUARTER-FINAL", "SEMI-FINAL", "THE FINAL" };
static const char * const O_NAME[N_OPP]  = { "KID COMET", "BIG RUCK", "IRONSIDES", "THE CHAMPION" };
static const char * const O_STYLE[N_OPP] = { "QUICK JABBER", "BIG HOOKS", "BLOCK AND COUNTER", "PATIENT AND SHARP" };
static const u8 O_TONE[N_OPP]   = { 1, 4, 2, 5 };
static const u8 O_BLD[N_OPP]    = { B_LIGHT, B_STOCKY, B_HEAVY, B_TALL };
static const char * const B_NAME[N_BUILDS] = { "LIGHT", "MIDDLE", "HEAVY", "TALL", "STOCKY" };
static const u8 O_RANGE[N_OPP]  = { 26, 21, 24, 27 };
static const u8 O_ATTACK[N_OPP] = { 130, 150, 110, 140 };
static const u8 O_JAB[N_OPP]    = { 70, 30, 50, 55 };
static const u8 O_HOOK[N_OPP]   = { 20, 55, 30, 25 };
static const u8 O_BLOCK[N_OPP]  = { 70, 80, 120, 170 };   /* chance to defend a punch it sees coming (/256) */
static const u8 O_DUCK[N_OPP]   = { 90, 40, 50, 110 };    /* of the punches it defends, how many it ducks (/256) */
static const u8 O_COUNTER[N_OPP] = { 90, 120, 160, 200 }; /* defended: hit back straight away */
static const u8 O_COMBO[N_OPP]   = { 110, 80, 100, 150 }; /* landed: throw a follow-up */
static const u8 O_REACT[N_OPP]  = { 9, 9, 7, 6 };
static const u8 O_PATIENCE[N_OPP] = { 45, 55, 60, 50 };  /* in range this long (frames) without a punch: throw one */
/* signature punches: animation, damage, chance per decision (/256), cool-down (frames) */
static const u8 O_COL[N_OPP]    = { 1, 2, 4, 3 };      /* blue, green, purple, gold */
static const u8 O_SIG[N_OPP]    = { A_SIG_FLURRY, A_SIG_HAY, A_SIG_SHELL, A_SIG_UPPER };
static const u8 O_SIGDMG[N_OPP] = { 7, 26, 22, 28 };   /* the flurry is three of these */
static const u8 O_SIGRATE[N_OPP] = { 70, 80, 64, 100 };
static const u16 O_SIGCD[N_OPP] = { 300, 330, 360, 280 };
static const char * const O_SIGNAME[N_OPP] = { "THE FLURRY", "THE HAYMAKER", "THE SHELL", "THE FEINT" };

/* the referee and the card girl share one set of sprites; so does the bag in the gym */
typedef struct { s16 x; s8 dir; u8 st, t, buf, who; u16 shown, fr; } FIGURE;
static FIGURE ref;
static s16 girl_x2;      /* the card girl, in half pixels; off screen when >= 360 */
static u8 girl_on;
/* the gym */
static s16 bag_a, bag_v; /* angle and speed, 1/16 degree */
static u16 gym_hits, gym_combo, gym_best, gym_last;
#define BAG_X     104
#define BAG_TOP   56

/* ---------------------------------------------------------------- helpers */
static u16 rand16(void) {
    u16 lsb;
    lsb = (u16)(rnd & 1U);
    rnd = (u16)(rnd >> 1);
    if (lsb) rnd = (u16)(rnd ^ 0xB400U);
    return rnd;
}
static u8 rand8(void) { return (u8)(rand16() & 255U); }
static s16 absv(s16 v) { if (v < 0) return (s16)(0 - v); return v; }
static u8 slen(const char *t) { u8 n; n = 0; while (t[n]) n++; return n; }
/* signed divide by a small constant, without a signed divide */
static s16 sdiv(s16 v, u8 d) {
    if (v < 0) return (s16)(0 - (s16)((u16)(0 - v) / d));
    return (s16)((u16)v / d);
}

static void set_pal(u16 *base, u8 p, u16 c0, u16 c1, u16 c2, u16 c3) {
    u16 *q;
    q = base + (u16)p * 4;
    q[0] = c0; q[1] = c1; q[2] = c2; q[3] = c3;
}

/* ---------------------------------------------------------------- text */
static void put_text(u8 x, u8 y, const char *t, u8 pal) {
    u16 *m;
    u8 ch;
    m = MAP1 + (u16)y * 32 + x;
    while (*t && x < 20) {
        ch = (u8)*t;
        if (ch >= 'a' && ch <= 'z') ch = (u8)(ch - 32);
        *m++ = (u16)((UI_BASE + char_tile[(ch - 32) & 63]) | ((u16)pal << 9));
        t++; x++;
    }
}
static void put_centre(u8 y, const char *t, u8 pal) { put_text((u8)(10 - (slen(t) >> 1)), y, t, pal); }
static void clear_row(u8 y) {
    u16 *m;
    u8 x;
    m = MAP1 + (u16)y * 32;
    for (x = 0; x < 32; x++) m[x] = (u16)(UI_BASE + T_BLANK);
}
static void clear_text(void) { u8 y; for (y = 0; y < 19; y++) clear_row(y); }
static void num2(char *b, u8 v) {
    b[0] = (char)('0' + v / 10U); b[1] = (char)('0' + (v - (v / 10U) * 10U)); b[2] = 0;
    if (b[0] == '0') b[0] = ' ';
}

/* a bar of 8 tiles; fills from the left, or from the right when rev */
static void put_bar(u8 x, u8 y, u16 v, u16 vmax, u8 pal, u8 rev) {
    u16 px, i;
    u16 *m;
    s16 n;
    m = MAP1 + (u16)y * 32 + x;
    if (v > vmax) v = vmax;
    px = (u16)(((u32)v * 64UL) / (u32)vmax);
    for (i = 0; i < 8; i++) {
        n = (s16)px - (s16)(i * 8U);
        if (n < 0) n = 0;
        if (n > 8) n = 8;
        if (rev) m[7 - i] = (u16)((UI_BASE + T_BARR0 + (u16)n) | ((u16)pal << 9));
        else m[i] = (u16)((UI_BASE + T_BAR0 + (u16)n) | ((u16)pal << 9));
    }
}

/* ---------------------------------------------------------------- boxers on screen */
static void load_boxer_pal(u8 i) {
    const u16 *t;
    t = skin_tones[bx[i].tone];
    set_pal(SPAL, i, 0, t[0], t[1], COL[bx[i].col]);
}
/* the tell: he flashes white while he holds the wind-up */
static void flash_boxer_pal(u8 i, u8 on) {
    if (on) set_pal(SPAL, i, 0, 0x0FFF, 0x0BBB, COL[bx[i].col]);
    else load_boxer_pal(i);
}

static void hide_sprites(u8 sbase, u8 n);
static void hide_boxer(u8 i) {
    u8 s, n;
    if (i == 0) hide_sprites(SPR_TUTU, 2);
    for (s = 0; s < BOX_POOL; s++) {
        n = (u8)(SPR_BOXER(i) + s);
        SPR_RAM[(u16)n * 4 + 1] = 0;
    }
    SPR_RAM[(u16)(SPR_SHADOW + (u16)i * 2) * 4 + 1] = 0;
    SPR_RAM[(u16)(SPR_SHADOW + (u16)i * 2 + 1) * 4 + 1] = 0;
    bx[i].shown = 0xFFFFU;
}

static void spr(u8 n, u16 tile, s16 x, s16 y, u8 pal, u8 flip) {
    u8 *p;
    p = SPR_RAM + (u16)n * 4;
    if (x < -8 || x > 167 || y < -8 || y > 159) { p[1] = 0; return; }
    p[0] = (u8)(tile & 255U);
    p[1] = (u8)(0x18U | ((tile >> 8) & 1U) | flip);
    p[2] = (u8)x;
    p[3] = (u8)y;
    SPR_PALR[n] = pal;
}

/* copy a frame's tiles into the back buffer, then point the sprites at it */
static void draw_boxer(u8 i) {
    BOXER *b;
    const FRAME *f;
    u16 fi, base, t, s;
    s16 sx, sy;
    u8 n, c, r, k, used;
    u16 *dst;
    const u16 *src;
    b = &bx[i];
    fi = (u16)(anims[b->anim].start + b->fr);
    f = &build_frames[b->bld][fi];
    if (fi != b->shown) {
        /* copy the new frame's tiles, packed, into the buffer not on screen */
        b->buf = (u8)(b->buf ^ 1U);
        base = (u16)(BUF_BASE + (u16)i * (BOX_POOL * 2U) + (u16)b->buf * BOX_POOL);
        used = 0;
        for (s = 0; s < N_SLOTS; s++) {
            t = f->slot[s];
            if (t == SLOT_EMPTY) continue;
            dst = TRAM + (base + used) * 8U;
            src = boxer_tiles[t];
            for (k = 0; k < 8; k++) dst[k] = src[k];
            used++;
        }
        b->shown = fi;
    }
    base = (u16)(BUF_BASE + (u16)i * (BOX_POOL * 2U) + (u16)b->buf * BOX_POOL);
    sy = (s16)(FEET - FRAME_H);
    used = 0; c = 0; r = 0;
    for (s = 0; s < N_SLOTS; s++) {
        if (f->slot[s] != SLOT_EMPTY) {
            n = (u8)(SPR_BOXER(i) + used);
            if (b->dir > 0) {
                sx = (s16)(b->x - HIPX + (s16)c * 8);
                spr(n, (u16)(base + used), sx, (s16)(sy + (s16)r * 8), i, 0);
            } else {
                sx = (s16)(b->x + HIPX - (s16)c * 8 - 7);
                spr(n, (u16)(base + used), sx, (s16)(sy + (s16)r * 8), i, 0x80U);
            }
            used++;
        }
        c++;
        if (c == BOX_COLS) { c = 0; r++; }
    }
    /* hide the rest of this boxer's sprites */
    for (; used < BOX_POOL; used++) SPR_RAM[(u16)(SPR_BOXER(i) + used) * 4 + 1] = 0;
    /* the tutu, round your hips */
    if (i == 0) {
        if (tutu) {
            if (b->dir > 0) sx = (s16)(b->x - HIPX + f->hip[0] - 8);
            else sx = (s16)(b->x + HIPX - f->hip[0] - 8);
            sy = (s16)(FEET - FRAME_H + f->hip[1] - 9);
            spr(SPR_TUTU, FX_BASE + FX_TUTU, sx, sy, 0, 0);
            spr(SPR_TUTU + 1, FX_BASE + FX_TUTU + 1, (s16)(sx + 8), sy, 0, 0);
        } else hide_sprites(SPR_TUTU, 2);
    }
    /* shadow under the feet */
    spr((u8)(SPR_SHADOW + (u16)i * 2), FX_BASE + FX_SHADOW_L, (s16)(b->x - 6), (s16)(FEET - 5), 3, 0);
    spr((u8)(SPR_SHADOW + (u16)i * 2 + 1), FX_BASE + FX_SHADOW_R, (s16)(b->x + 2), (s16)(FEET - 5), 3, 0);
}

/* the referee, card girl or heavy bag: same double-buffered packing as the boxers */
static void draw_fig(u8 sbase, u8 pool, u16 tbase, FIGURE *g, s16 x, s16 top, u8 hipx, u8 pal) {
    const FIG *f;
    u16 base, t, s;
    s16 sx;
    u8 n, c, r, k, used;
    u16 *dst;
    const u16 *src;
    f = &figs[g->fr];
    if (g->fr != g->shown) {
        g->buf = (u8)(g->buf ^ 1U);
        base = (u16)(tbase + (u16)g->buf * pool);
        used = 0;
        for (s = 0; s < FIG_SLOTS; s++) {
            t = f->slot[s];
            if (t == SLOT_EMPTY) continue;
            dst = TRAM + (base + used) * 8U;
            src = fig_tiles[t];
            for (k = 0; k < 8; k++) dst[k] = src[k];
            used++;
        }
        g->shown = g->fr;
    }
    base = (u16)(tbase + (u16)g->buf * pool);
    used = 0; c = 0; r = 0;
    for (s = 0; s < FIG_SLOTS; s++) {
        if (f->slot[s] != SLOT_EMPTY && used < pool) {
            n = (u8)(sbase + used);
            if (g->dir >= 0) {
                sx = (s16)(x - hipx + (s16)c * 8);
                spr(n, (u16)(base + used), sx, (s16)(top + (s16)r * 8), pal, 0);
            } else {
                sx = (s16)(x + hipx - (s16)c * 8 - 7);
                spr(n, (u16)(base + used), sx, (s16)(top + (s16)r * 8), pal, 0x80U);
            }
            used++;
        }
        c++;
        if (c == FIG_COLS) { c = 0; r++; }
    }
    for (; used < pool; used++) SPR_RAM[(u16)(sbase + used) * 4 + 1] = 0;
}
static void hide_sprites(u8 sbase, u8 n) {
    u8 k;
    for (k = 0; k < n; k++) SPR_RAM[(u16)(sbase + k) * 4 + 1] = 0;
}

/* a frame box in screen space */
static void screen_box(u8 i, const u8 *bb, s16 *x0, s16 *y0, s16 *x1, s16 *y1) {
    BOXER *b;
    b = &bx[i];
    *y0 = (s16)(FEET - FRAME_H + bb[1]);
    *y1 = (s16)(FEET - FRAME_H + bb[3]);
    if (b->dir > 0) { *x0 = (s16)(b->x - HIPX + bb[0]); *x1 = (s16)(b->x - HIPX + bb[2]); }
    else { *x0 = (s16)(b->x + HIPX - bb[2]); *x1 = (s16)(b->x + HIPX - bb[0]); }
}

/* ---------------------------------------------------------------- animation */
static void set_anim(u8 i, u8 a) {
    BOXER *b;
    u16 h;
    b = &bx[i];
    b->anim = a; b->fr = 0;
    h = (u16)build_frames[b->bld][anims[a].start].hold;
    h = (u16)((h * b->speed) >> 2);
    if (h == 0) h = 1;
    b->t = (u8)h;
}

/* advance one frame; returns 1 when a non-looping animation has finished */
static u8 step_anim(u8 i) {
    BOXER *b;
    u16 h;
    const ANIM *a;
    b = &bx[i];
    a = &anims[b->anim];
    if (b->t > 1) { b->t--; return 0; }
    if ((u8)(b->fr + 1) >= a->n) {
        if (!a->loop) { b->t = 1; return 1; }
        b->fr = 0;
    } else b->fr++;
    h = (u16)build_frames[b->bld][a->start + b->fr].hold;
    if (build_frames[b->bld][a->start + b->fr].flags & F_RESET) b->hit_done = 0;   /* flurries land more than once */
    h = (u16)((h * b->speed) >> 2);
    if (b->sta < 25 && (b->state == S_PUNCH)) h++;        /* tired: slower punches */
    if (h == 0) h = 1;
    b->t = (u8)h;
    return 0;
}

static const FRAME *cur_frame(u8 i) { return &build_frames[bx[i].bld][anims[bx[i].anim].start + bx[i].fr]; }

static void go(u8 i, u8 st) {
    BOXER *b;
    b = &bx[i];
    b->state = st;
    if (st == S_IDLE) set_anim(i, A_STANCE);
    else if (st == S_STEP) { if (b->anim != A_STEP) set_anim(i, A_STEP); }
    else if (st == S_BLOCK) set_anim(i, A_BLOCK);
    else if (st == S_DUCK) set_anim(i, A_DUCK);
    else if (st == S_HIT) set_anim(i, A_HIT);
    else if (st == S_DOWN) set_anim(i, A_DOWN);
    else if (st == S_GETUP) set_anim(i, A_GETUP);
    else if (st == S_WIN) set_anim(i, A_WIN);
    else if (st == S_LOSE) set_anim(i, A_LOSE);
    else if (st == S_DAZED) set_anim(i, A_DAZED);
}

static void throw_punch(u8 i, u8 p) {
    BOXER *b;
    b = &bx[i];
    if (b->sta < P_COST[p]) b->sta = 0; else b->sta = (u8)(b->sta - P_COST[p]);
    b->punch = p; b->hit_done = 0; b->state = S_PUNCH; b->sig_hit = 0;
    if (p == P_SIG) { set_anim(i, O_SIG[opp]); sfx(SFX_LOCK); }
    else set_anim(i, P_ANIM[p]);
    if (p == P_POWER) sfx(SFX_BOOST);
}

static void add_meter(u8 i, u8 n) {
    BOXER *b;
    b = &bx[i];
    if (b->cpu) return;
    if ((u16)b->meter + n >= 100U) b->meter = 100; else b->meter = (u8)(b->meter + n);
}

static void move_x(u8 i, s16 dir16) {
    /* dir16: +/- speed in 1/16 px, in screen direction */
    BOXER *b;
    s16 o, nx;
    b = &bx[i];
    b->sub = (s16)(b->sub + dir16);
    while (b->sub >= 16) { b->sub = (s16)(b->sub - 16); b->x++; }
    while (b->sub < 0) { b->sub = (s16)(b->sub + 16); b->x--; }
    o = bx[i ^ 1].x;
    nx = b->x;
    if (nx < RING_L) nx = RING_L;
    if (nx > RING_R) nx = RING_R;
    if (b->dir > 0 && nx > o - CLOSE) nx = (s16)(o - CLOSE);
    if (b->dir < 0 && nx < o + CLOSE) nx = (s16)(o + CLOSE);
    b->x = nx;
}

/* ---------------------------------------------------------------- hits */
static u8 overlap(s16 ax0, s16 ay0, s16 ax1, s16 ay1, s16 bx0, s16 by0, s16 bx1, s16 by1) {
    if (ax1 < bx0 || bx1 < ax0 || ay1 < by0 || by1 < ay0) return 0;
    return 1;
}

/* ---------------------------------------------------------------- the referee */
static u8 ref_target;    /* which boxer he's counting over */
static u8 ref_seen;      /* the count he's shown */
static s16 ref_spot(void) {
    s16 x, o;
    /* between them, by the fallen man's feet; if the other boxer is pinned
       on the ropes there, behind the fallen man's head instead */
    x = (s16)(bx[ref_target].x + (s16)bx[ref_target].dir * 26);
    o = bx[ref_target ^ 1U].x;
    if (absv((s16)(o - x)) < 22 && (o <= RING_L + 4 || o >= RING_R - 4))
        x = (s16)(bx[ref_target].x - (s16)bx[ref_target].dir * 36);
    if (x < 14) x = 14;
    if (x > 146) x = 146;
    return x;
}
static void ref_call(u8 d) {
    s16 x;
    ref_target = d; ref_seen = 0;
    x = ref_spot();
    if (ref.st == RF_OFF) {
        /* he steps in from the nearer side of the ring */
        if (x < 80) ref.x = -12; else ref.x = 172;
    }
    ref.st = RF_IN; ref.t = 0;
}
static void ref_tick(void) {
    s16 x;
    BOXER *d;
    if (ref.st == RF_OFF) return;
    ref.t++;
    d = &bx[ref_target];
    if (ref.st == RF_IN || ref.st == RF_OUT) {
        if (ref.st == RF_IN) x = ref_spot();
        else if (ref.x < 80) x = -14; else x = 174;
        if (ref.x < x) { ref.x = (s16)(ref.x + 2); ref.dir = 1; if (ref.x > x) ref.x = x; }
        else if (ref.x > x) { ref.x = (s16)(ref.x - 2); ref.dir = -1; if (ref.x < x) ref.x = x; }
        ref.fr = (u16)(FIG_REF_WALK0 + ((ref.t >> 3) & 1U));
        if (ref.x == x) {
            if (ref.st == RF_OUT) { ref.st = RF_OFF; return; }
            ref.st = RF_COUNT; ref.t = 0;
        }
        return;
    }
    if (ref.st == RF_COUNT || ref.st == RF_IN) {
        /* the referee sends the other boxer away to give himself room */
        BOXER *o;
        o = &bx[ref_target ^ 1U];
        if (o->x >= ref.x && o->x < ref.x + 20 && o->x < RING_R) o->x++;
        if (o->x < ref.x && o->x > ref.x - 20 && o->x > RING_L) o->x--;
    }
    if (ref.st == RF_COUNT) {
        /* face the man on the canvas; the arm comes down with each number */
        if (d->x < ref.x) ref.dir = -1; else ref.dir = 1;
        if (d->count != ref_seen) { ref_seen = d->count; ref.t = 0; }
        if (ref.t < 16 && ref_seen) ref.fr = FIG_REF_DOWN; else ref.fr = FIG_REF_UP;
        return;
    }
    if (ref.st == RF_BOX) {
        ref.fr = FIG_REF_BOX;
        if (ref.t > 40) { ref.st = RF_OUT; ref.t = 0; }
        return;
    }
    if (ref.st == RF_WAVE) {
        if ((ref.t >> 4) & 1U) ref.fr = FIG_REF_WAVE; else ref.fr = FIG_REF_BOX;
    }
}

static void knockdown(u8 d) {
    BOXER *b;
    b = &bx[d];
    b->hp = 0; b->kd++;
    b->count = 0; b->count_t = 0; b->mash = 0;
    /* the CPU decides now when it will beat the count (10 = it won't) */
    b->getup_at = (u8)(3 + (u16)b->kd * 2 + (rand8() & 3U));
    go(d, S_DOWN);
    ref_call(d);
    sfx(SFX_HEAVY);
}

static void check_hit(u8 a) {
    BOXER *A, *D;
    const FRAME *fa, *fd;
    s16 gx0, gy0, gx1, gy1, hx0, hy0, hx1, hy1, ox0, oy0, ox1, oy1;
    u8 d, hit, counter, guard;
    u16 dmg;
    A = &bx[a]; d = (u8)(a ^ 1U); D = &bx[d];
    if (A->state != S_PUNCH || A->hit_done) return;
    fa = cur_frame(a);
    if (!(fa->flags & F_ACTIVE)) return;
    fd = cur_frame(d);
    if (fd->flags & F_NOHIT) return;
    /* ducking slips everything but an uppercut */
    if ((fd->flags & F_LOW) && A->punch != P_UPPER && !(A->punch == P_SIG && opp == 3)) return;
    screen_box(a, fa->hit, &gx0, &gy0, &gx1, &gy1);
    screen_box(d, fd->head, &hx0, &hy0, &hx1, &hy1);
    screen_box(d, fd->body, &ox0, &oy0, &ox1, &oy1);
    hit = 0;
    if (overlap(gx0, gy0, gx1, gy1, hx0, hy0, hx1, hy1)) hit = 1;
    else if (overlap(gx0, gy0, gx1, gy1, ox0, oy0, ox1, oy1)) hit = 2;
    if (!hit) return;
    A->hit_done = 1;
    spark_x = (s16)(((gx0 + gx1) >> 1) - 4); spark_y = (s16)(((gy0 + gy1) >> 1) - 4);
    guard = 0;
    if (D->state == S_BLOCK) guard = 1;
    if (D->state == S_PUNCH && (fd->flags & F_GUARD)) guard = 1;     /* Ironsides in his shell */
    if (guard) {
        if (A->punch == P_POWER) {
            /* the power punch smashes through a guard */
            if (D->hp > 6) D->hp = (u8)(D->hp - 6); else D->hp = 1;
            go(d, S_HIT);
            if (D->dir > 0) D->sub = (s16)(D->sub - 96); else D->sub = (s16)(D->sub + 96);
            move_x(d, 0);
            sfx(SFX_HEAVY);
            spark_t = 10;
            return;
        }
        /* blocked: a little chip damage, both pushed apart */
        if (A->punch == P_SIG) { if (D->hp > 4) D->hp = (u8)(D->hp - 4); else D->hp = 1; }
        else if (D->hp > 1) D->hp--;
        if (D->dir > 0) { D->sub = (s16)(D->sub - 48); move_x(d, 0); } else { D->sub = (s16)(D->sub + 48); move_x(d, 0); }
        if (A->punch == P_SIG) add_meter(d, 12); else add_meter(d, 4);
        sfx(SFX_BLOCK);
        spark_t = 3;
        return;
    }
    counter = 0;
    if (D->state == S_PUNCH) counter = 1;
    if (D->state == S_DAZED) counter = 1;                 /* wide open */
    if (A->punch == P_SIG) { dmg = (u16)(((u16)O_SIGDMG[opp] * A->power) / 20U); A->sig_hit = 1; }
    else dmg = (u16)(((u16)P_DMG[A->punch] * A->power) / 20U);
    if (A->sta < 25 && A->punch != P_POWER) dmg = (u16)((dmg * 3U) >> 2);
    if (hit == 2) dmg = (u16)((dmg * 3U) >> 2);       /* body shots do a bit less */
    if (counter) dmg = (u16)(dmg << 1);
    if (dmg == 0) dmg = 1;
    A->landed++; A->dmg_round = (u16)(A->dmg_round + dmg);
    if (counter) add_meter(a, 14); else add_meter(a, 5);
    spark_t = 6;
    if (counter) spark_t = 12;
    if (A->punch == P_POWER || A->punch == P_SIG) spark_t = 16;
    if (dmg >= D->hp) { knockdown(d); return; }
    D->hp = (u8)(D->hp - dmg);
    if (D->stun < 4) D->stun++;          /* hits in a row: the CPU tightens its guard */
    A->stun = 0;
    if (D->state == S_DAZED) {
        /* stays dazed, but each hit wakes him up a bit */
        if (D->daze > 18) D->daze = (u8)(D->daze - 18); else D->daze = 1;
    } else go(d, S_HIT);
    if (D->dir > 0) D->sub = (s16)(D->sub - 64); else D->sub = (s16)(D->sub + 64);
    move_x(d, 0);
    if (A->punch == P_POWER || A->punch == P_SIG || counter) sfx(SFX_HEAVY);
    else if (A->punch == P_JAB) sfx(SFX_JAB);
    else sfx(SFX_THUMP);
}

/* ---------------------------------------------------------------- control */
static u8 toward(u8 i) { if (bx[i].dir > 0) return J_RIGHT; return J_LEFT; }
static u8 away(u8 i) { if (bx[i].dir > 0) return J_LEFT; return J_RIGHT; }

/* the shared part of player and CPU control: what the pad asks for */
static void control(u8 i, u8 held, u8 hit) {
    BOXER *b, *o;
    u8 dummy;
    b = &bx[i]; o = &bx[i ^ 1U];
    dummy = 0;
    if (b->state == S_PUNCH || b->state == S_HIT || b->state == S_DOWN || b->state == S_GETUP ||
        b->state == S_WIN || b->state == S_LOSE || b->state == S_DAZED) return;
    if (o->state == S_DOWN || o->state == S_GETUP) {
        /* no punching a boxer who is down, but you can walk away to a corner */
        if (held & (u8)(J_LEFT | J_RIGHT)) {
            if (b->state != S_STEP) go(i, S_STEP);
            if (held & J_RIGHT) move_x(i, (s16)W_STEP[b->bld]);
            else move_x(i, (s16)(0 - (s16)W_STEP[b->bld]));
            return;
        }
        if (b->state != S_IDLE) go(i, S_IDLE);
        return;
    }
    /* A + B together: the CPU's signature, or your power punch when the bar is full */
    if ((hit & (u8)(J_A | J_B)) && (u8)((held | hit) & (u8)(J_A | J_B)) == (u8)(J_A | J_B)) {
        if (b->cpu) { throw_punch(i, P_SIG); return; }
        if (b->meter >= 100) { b->meter = 0; throw_punch(i, P_POWER); return; }
    }
    if (hit & J_A) { throw_punch(i, P_JAB); return; }
    if (hit & J_B) {
        if (held & J_UP) throw_punch(i, P_UPPER);
        else throw_punch(i, P_HOOK);
        return;
    }
    if (held & J_DOWN) { if (b->state != S_DUCK) go(i, S_DUCK); return; }
    if ((held & away(i)) && o->state == S_PUNCH) { if (b->state != S_BLOCK) go(i, S_BLOCK); return; }
    if (held & (u8)(J_LEFT | J_RIGHT)) {
        if (b->state != S_STEP) go(i, S_STEP);
        if (held & J_RIGHT) move_x(i, (s16)W_STEP[b->bld]);
        else move_x(i, (s16)(0 - (s16)W_STEP[b->bld]));
        return;
    }
    if (b->state != S_IDLE) go(i, S_IDLE);
    (void)dummy;
}

/* the CPU decides what to press */
static u8 cpu_held, cpu_hit;
static u8 cpu_read;     /* already reacted to the punch you're throwing */
static u8 cpu_next;     /* queued follow-up: J_A jab, J_B hook, J_B|J_UP uppercut */
static u8 cpu_wait;     /* frames in range since his last punch */
static void cpu_think(u8 i) {
    BOXER *b, *o;
    s16 dist;
    u8 r, p, desp;
    u16 g;
    b = &bx[i]; o = &bx[i ^ 1U];
    cpu_hit = 0;
    dist = absv((s16)(o->x - b->x));
    desp = 0;                                        /* down to his last 10%: throws everything */
    if ((u16)b->hp * 10U <= (u16)b->hpmax) desp = 1;
    if (b->state == S_PUNCH) cpu_wait = 0;
    else if (dist <= (s16)O_RANGE[opp] + 6 && cpu_wait < 250U) cpu_wait++;
    /* you're down: walk off towards a neutral corner */
    if (o->state == S_DOWN || o->state == S_GETUP) {
        cpu_held = 0; cpu_next = 0; b->ai_hold = 0;
        if (dist < 48) cpu_held = away(i);
        return;
    }
    if (b->sig_cd && ((u8)mode_tk & 3U) == 0) b->sig_cd--;
    if (b->state == S_HIT || b->state == S_DOWN || b->state == S_GETUP || b->state == S_DAZED) { cpu_held = 0; cpu_next = 0; b->ai_hold = 0; return; }
    /* see your punch start: block or duck, checked every frame */
    if (o->state != S_PUNCH) cpu_read = 0;
    else if (!cpu_read && dist < 36 && b->state != S_PUNCH) {
        cpu_read = 1;
        g = (u16)O_BLOCK[opp] + (u16)b->stun * 45U;     /* hit a few times in a row: guard goes up */
        if (o->sta < 25) g = (u16)(g + 30U);            /* tired punches are easy to read */
        if (g > 235U) g = 235U;
        if ((u16)rand8() < g) {
            if (o->punch != P_UPPER && rand8() < O_DUCK[opp]) cpu_held = J_DOWN;
            else cpu_held = away(i);
            b->ai_hold = 14;
            if (rand8() < O_COUNTER[opp]) {
                if (cpu_held == J_DOWN) cpu_next = (u8)(J_B | J_UP);    /* duck under, come up with an uppercut */
                else cpu_next = J_B;                                   /* block, hook back */
            }
            return;
        }
    }
    /* holding a block or duck for a moment */
    if (b->ai_hold) { b->ai_hold--; return; }
    cpu_held = 0;
    /* a punch landed: maybe follow it up */
    if (b->state == S_PUNCH) {
        if (b->hit_done && !cpu_next && rand8() < O_COMBO[opp]) {
            if (b->punch == P_JAB) cpu_next = J_A;
            if (b->punch == P_JAB && (rand8() & 1)) cpu_next = J_B;
            if (b->punch == P_HOOK) cpu_next = (u8)(J_B | J_UP);
        }
        return;
    }
    /* queued combo or counter goes as soon as it can */
    if (cpu_next) {
        p = cpu_next; cpu_next = 0;
        if (dist < 34 && b->sta > 6) {
            cpu_hit = (u8)(p & (u8)(J_A | J_B));
            cpu_held = (u8)(p & J_UP);
            return;
        }
    }
    if (b->ai_t) { b->ai_t--; return; }
    b->ai_t = O_REACT[opp];
    if (desp) b->ai_t = (u8)(b->ai_t >> 1);
    /* the signature punch, now and then, from his favourite range */
    if (b->sig_cd == 0 && (b->sta > 20 || desp) && dist <= (s16)O_RANGE[opp] + 8 && rand8() < O_SIGRATE[opp]) {
        cpu_hit = (u8)(J_A | J_B); cpu_held = 0;
        b->sig_cd = (u8)(O_SIGCD[opp] >> 2);       /* counted down every 4th frame below */
        return;
    }
    /* you're ducking and close: uppercut */
    if (o->state == S_DUCK && dist < 28 && rand8() < 160) { cpu_hit = J_B; cpu_held = J_UP; return; }
    /* you missed: counter */
    if (o->state == S_PUNCH && o->hit_done == 0 && o->fr >= 3 && dist < 30 && rand8() < 140) { cpu_hit = J_B; return; }
    /* tired: back off and get some breath back */
    if (b->sta < 8 && dist < 40 && !desp) { cpu_held = away(i); b->ai_t = 10; return; }
    /* range */
    if (dist > (s16)O_RANGE[opp] + 4) { cpu_held = toward(i); b->ai_t = 4; return; }
    if (dist < (s16)O_RANGE[opp] - 6 && !desp && rand8() < 90) { cpu_held = away(i); b->ai_t = 6; return; }
    /* attack: harder when you're tired or hurt */
    r = O_ATTACK[opp];
    if (o->sta < 25 || o->hp < (u8)(o->hpmax >> 2)) r = (u8)(r + 60U);
    if (desp) { if (r < 165U) r = (u8)(r + 90U); else r = 255U; }
    if (cpu_wait >= O_PATIENCE[opp]) r = 255U;      /* he's waited long enough */
    if ((b->sta > 12 || (desp && b->sta > 6)) && rand8() < r) {
        r = rand8();
        if (r < O_JAB[opp]) cpu_hit = J_A;
        else if (r < (u8)(O_JAB[opp] + O_HOOK[opp])) cpu_hit = J_B;
        else { cpu_hit = J_B; cpu_held = J_UP; }
    }
    else if (b->sta > 4 && rand8() < (u8)(r >> 1)) cpu_hit = J_A;   /* tired: keep the jab going, don't just stand there */
}

static void boxer_tick(u8 i, u8 held, u8 hit) {
    BOXER *b;
    u8 done;
    b = &bx[i];
    control(i, held, hit);
    done = step_anim(i);
    switch (b->state) {
    case S_PUNCH:
        if (done) {
            if (!b->hit_done) { if (b->sta > 2) b->sta = (u8)(b->sta - 2); else b->sta = 0; }   /* a miss costs more */
            if (b->punch == P_SIG && !b->sig_hit) {
                /* you dodged or blocked his signature: he's wide open */
                b->daze = 90;
                go(i, S_DAZED);
                add_meter((u8)(i ^ 1U), 30);
                msg_t = 60;
                sfx(SFX_PICKUP);
            } else go(i, S_IDLE);
        }
        break;
    case S_DAZED:
        if (b->daze) b->daze--;
        if (b->daze == 0) go(i, S_IDLE);
        break;
    case S_HIT:
        if (done) go(i, S_IDLE);
        break;
    case S_BLOCK:
        if (!(held & away(i))) go(i, S_IDLE);
        break;
    case S_DUCK:
        if (!(held & J_DOWN)) go(i, S_IDLE);
        break;
    case S_DOWN:
        /* lying down he's wider than standing: slide him in off the screen edge,
           and the other boxer back to make room */
        if (b->dir > 0 && b->x < DOWN_REACH) { b->x++; if (bx[i ^ 1U].x < b->x + CLOSE) bx[i ^ 1U].x = (s16)(b->x + CLOSE); }
        if (b->dir < 0 && b->x > 159 - DOWN_REACH) { b->x--; if (bx[i ^ 1U].x > b->x - CLOSE) bx[i ^ 1U].x = (s16)(b->x - CLOSE); }
        /* the count: one a second once he's on the canvas */
        if (done) {
            b->count_t++;
            if (b->count_t >= 60) {
                b->count_t = 0; b->count++;
                sfx(SFX_MOVE);
            }
            if (hit & (J_A | J_B)) b->mash++;
            if (mode != G_FIGHT) break;
            if (b->count >= 10 || b->kd >= 3) { result = (u8)(i ^ 1U); mode = G_RESULT; mode_tk = 0; ref.st = RF_WAVE; ref.t = 0; }
            else if (b->cpu && b->count >= b->getup_at) go(i, S_GETUP);
            else if (!b->cpu && b->mash >= (u8)(6 + (u16)b->kd * 5) && b->count >= 2) go(i, S_GETUP);
        }
        break;
    case S_GETUP:
        if (done) {
            b->hp = (u8)(((u16)b->hpmax * (u16)(4U - b->kd)) >> 3);
            go(i, S_IDLE);
            if (ref.st != RF_OFF) { ref.st = RF_BOX; ref.t = 0; }
        }
        break;
    default:
        break;
    }
    /* stamina comes back when you're not throwing */
    if (b->state != S_PUNCH && b->sta < 100 && ((u8)mode_tk & 7U) == 0) b->sta++;
}

/* ---------------------------------------------------------------- fight */
static void reset_positions(void) {
    bx[0].x = 56; bx[0].sub = 0; bx[0].dir = 1;
    bx[1].x = 104; bx[1].sub = 0; bx[1].dir = -1;
    go(0, S_IDLE); go(1, S_IDLE);
}

static void setup_boxer(u8 i, u8 tone, u8 team, u8 cpu, u8 bld) {
    BOXER *b;
    b = &bx[i];
    b->tone = tone; b->team = team; b->cpu = cpu;
    b->col = col_sel;
    if (!team && tutu) b->col = C_PINK;
    if (team) {
        /* the opponent's colours, unless they're yours */
        b->col = O_COL[opp];
        if (b->col == col_sel) { if (col_sel == 0) b->col = 1; else b->col = 0; }
    }
    b->meter = 0; b->sig_hit = 0; b->sig_cd = 15; b->daze = 0;
    b->hpmax = W_HP[bld]; b->hp = b->hpmax; b->sta = 100;
    b->power = W_POWER[bld]; b->speed = W_SPEED[bld]; b->bld = bld;
    b->kd = 0; b->landed = 0; b->dmg_round = 0;
    b->ai_t = 30; b->ai_hold = 0; b->buf = 0; b->shown = 0xFFFFU;
    cpu_wait = 0;
    load_boxer_pal(i);
}

static void hud(void) {
    char t[4];
    put_bar(0, 0, bx[0].hp, bx[0].hpmax, 1, 0);
    put_bar(12, 0, bx[1].hp, bx[1].hpmax, 2, 1);
    put_bar(0, 1, bx[0].sta, 100, 3, 0);
    put_bar(12, 1, bx[1].sta, 100, 3, 1);
    /* your power bar: flashes when it's full */
    if (bx[0].meter >= 100 && ((u8)mode_tk & 8U)) put_bar(0, 2, bx[0].meter, 100, 3, 0);
    else put_bar(0, 2, bx[0].meter, 100, 0, 0);
    if (bx[0].meter >= 100) put_text(8, 2, "A+B", 0); else put_text(8, 2, "   ", 0);
    t[0] = 'R'; t[1] = (char)('0' + round_no); t[2] = 0;
    put_text(9, 0, t, 0);
    num2(t, sec_left);
    put_text(9, 1, t, 0);
}

static void start_round(void) {
    u8 i;
    reset_positions();
    for (i = 0; i < 2; i++) { bx[i].kd = 0; bx[i].dmg_round = 0; bx[i].stun = 0; }
    cpu_next = 0; cpu_read = 0;
    bx[1].sig_cd = 15;
    sec_left = ROUND_SECS; sec_t = 0;
    clear_text();
    ref.st = RF_OFF;
    /* the card girl walks the round number across the front of the ring */
    girl_x2 = -40; girl_on = 1;
    bell_t = 150;
    mode = G_FIGHT; mode_tk = 0;
}

static void start_bout(void) {
    setup_boxer(0, tone_sel, 0, 0, wclass);
    setup_boxer(1, O_TONE[opp], 1, 1, O_BLD[opp]);
    /* later opponents are a bit tougher than their build */
    bx[1].hpmax = (u8)(bx[1].hpmax + (u16)opp * 10U); bx[1].hp = bx[1].hpmax;
    score_r[0] = 0; score_r[1] = 0;
    round_no = 1;
    /* the HUD bars in their shorts' colours */
    set_pal(PAL1, 1, 0, COL_HUD[bx[0].col], 0x0101, 0x0000);
    set_pal(PAL1, 2, 0, COL_HUD[bx[1].col], 0x0101, 0x0000);
    start_round();
}

static void fight_frame(void) {
    u8 i;
    if (bell_t) {
        bell_t--;
        {
            char t[10];
            t[0] = 'R'; t[1] = 'O'; t[2] = 'U'; t[3] = 'N'; t[4] = 'D'; t[5] = ' '; t[6] = (char)('0' + round_no); t[7] = 0;
            if (bell_t > 20) put_centre(4, t, 0);
            else if (bell_t > 1) { clear_row(4); put_centre(4, "BOX!", 0); }
            else clear_row(4);
            if (bell_t == 20) ring_bell(1);          /* ding: box! */
        }
        if (girl_on) { girl_x2 = (s16)(girl_x2 + 3); if (girl_x2 > 360) girl_on = 0; }
        boxer_tick(0, 0, 0); boxer_tick(1, 0, 0);
        return;
    }
    girl_on = 0;
    ref_tick();
    /* player */
    boxer_tick(0, pad, press);
    /* CPU */
    cpu_think(1);
    boxer_tick(1, cpu_held, cpu_hit);
    check_hit(0);
    check_hit(1);
    if (mode != G_FIGHT) return;
    /* the count on screen */
    clear_row(3); clear_row(4);
    if (msg_t) { msg_t--; if ((msg_t >> 2) & 1U) put_centre(3, "WIDE OPEN!", 0); }
    for (i = 0; i < 2; i++)
        if (bx[i].state == S_DOWN && bx[i].count) {
            char t[3];
            num2(t, bx[i].count);
            put_centre(4, t, 0);
        }
    /* the clock stops while someone is down */
    if (bx[0].state != S_DOWN && bx[1].state != S_DOWN && bx[0].state != S_GETUP && bx[1].state != S_GETUP) {
        if (++sec_t >= 60) {
            sec_t = 0;
            if (sec_left) sec_left--;
            if (sec_left == 0) {
                /* round over: score it */
                if (bx[0].dmg_round > bx[1].dmg_round) score_r[0]++;
                else if (bx[1].dmg_round > bx[0].dmg_round) score_r[1]++;
                ring_bell(3);                    /* end of the round */
                mode = G_BREAK; mode_tk = 0;
            }
        }
    }
}

static void break_frame(void) {
    char t[12];
    if (mode_tk == 1) {
        clear_text();
        t[0] = 'E'; t[1] = 'N'; t[2] = 'D'; t[3] = ' '; t[4] = 'O'; t[5] = 'F'; t[6] = ' ';
        t[7] = 'R'; t[8] = (char)('0' + round_no); t[9] = 0;
        put_centre(4, t, 0);
        put_text(2, 6, "YOU", 1);
        put_text(14, 6, O_NAME[opp], 2);
        if (bx[0].landed > 99) num2(t, 99); else num2(t, (u8)bx[0].landed);
        put_text(2, 7, "HITS", 0); put_text(7, 7, t, 0);
        go(0, S_IDLE); go(1, S_IDLE);
    }
    if (mode_tk > 150) {
        if (round_no >= N_ROUNDS) {
            /* the judges */
            if (score_r[0] > score_r[1]) result = 0;
            else if (score_r[1] > score_r[0]) result = 1;
            else if (bx[0].landed >= bx[1].landed) result = 0;
            else result = 1;
            mode = G_RESULT; mode_tk = 0; result = (u8)(result | 0x80U);
            return;
        }
        /* the corner patches them up */
        bx[0].hp = (u8)(bx[0].hp + (bx[0].hpmax >> 2)); if (bx[0].hp > bx[0].hpmax) bx[0].hp = bx[0].hpmax;
        bx[1].hp = (u8)(bx[1].hp + (bx[1].hpmax >> 2)); if (bx[1].hp > bx[1].hpmax) bx[1].hp = bx[1].hpmax;
        bx[0].sta = 100; bx[1].sta = 100;
        round_no++;
        start_round();
    }
}

static void result_frame(void) {
    u8 w, dec;
    w = (u8)(result & 1U); dec = (u8)(result & 0x80U);
    if (mode_tk == 1) {
        clear_text();
        if (dec) put_centre(3, "THE JUDGES' DECISION", 0);
        else if (bx[w ^ 1U].kd >= 3) put_centre(3, "T.K.O.", 0);
        else put_centre(3, "K.O.!", 0);
        if (w == 0) put_centre(5, "YOU WIN!", 1);
        else put_centre(5, "YOU LOSE", 2);
        go(w, S_WIN);
        if (bx[w ^ 1U].state != S_DOWN) go((u8)(w ^ 1U), S_LOSE);
        if (dec) ref.st = RF_OFF;
        ring_bell(5);                            /* it's over */
    }
    ref_tick();
    boxer_tick(0, 0, 0); boxer_tick(1, 0, 0);
    if (mode_tk > 120 && (press & J_A)) {
        ref.st = RF_OFF;
        if (w == 0) {
            opp++;
            if (opp >= N_OPP) {
                clear_text();
                put_centre(4, "TOURNAMENT CHAMPION!", 1);
                put_centre(6, "PRESS A", 0);
                opp = 0;
                mode = G_TITLE; mode_tk = 200;
                return;
            }
            mode = G_LADDER; mode_tk = 0;
        } else {
            mode = G_TITLE; mode_tk = 0;
        }
    }
}

/* ---------------------------------------------------------------- menus */
static void title_frame(void) {
    if (mode_tk == 1) {
        clear_text();
        put_centre(3, "KNS : GPB", 1);
        put_centre(4, "GENERIC POLYGON BOXING", 0);
        put_centre(16, "PRESS A", 0);
        put_centre(18, "STUDIO SO NOT KANSAI", 0);
        setup_boxer(0, 2, 0, 1, B_MIDDLE);
        hide_boxer(1);
        bx[0].x = 76; bx[0].dir = 1;
        go(0, S_IDLE);
        bx[1].x = 200;
    }
    /* shadow-boxing */
    if (bx[0].state == S_IDLE && ((u8)mode_tk & 63U) == 0) {
        u8 r;
        r = rand8();
        if (r < 100) throw_punch(0, P_JAB);
        else if (r < 160) throw_punch(0, P_HOOK);
        else if (r < 200) throw_punch(0, P_UPPER);
    }
    {
        u8 done;
        done = step_anim(0);
        if (bx[0].state == S_PUNCH && done) go(0, S_IDLE);
    }
    /* up up down down left right left right B A */
    if (press) {
        if (press == KONAMI[konami_k]) konami_k++;
        else if (press == KONAMI[0]) konami_k = 1;
        else konami_k = 0;
        if (konami_k == 10) {
            konami_k = 0;
            tutu = (u8)(tutu ^ 1U);
            sfx(SFX_FINISH);
            clear_row(6);
            if (tutu) put_centre(6, "TUTU!", 1);
            setup_boxer(0, 2, 0, 1, B_MIDDLE);
            return;                              /* that A doesn't start the game */
        }
    }
    if (mode_tk > 30 && (press & J_A)) { sfx(SFX_OK); mode = G_MENU; mode_tk = 0; }
}

static void menu_frame(void) {
    if (mode_tk == 1) {
        clear_text();
        put_centre(3, "KNS : GPB", 1);
    }
    if (press & (u8)(J_UP | J_DOWN)) { menu_sel = (u8)(menu_sel ^ 1U); sfx(SFX_MOVE); }
    put_text(7, 6, "  FIGHT", 0);
    put_text(7, 8, "  TRAIN", 0);
    put_text(7, (u8)(6 + (u16)menu_sel * 2), ">", 0);
    step_anim(0);
    if (bx[0].state == S_PUNCH && bx[0].t == 1) go(0, S_IDLE);
    if (mode_tk > 10 && (press & J_A)) { sfx(SFX_OK); mode = G_SELECT; mode_tk = 0; }
}

static void select_frame(void) {
    char t[4];
    u8 y;
    if (mode_tk == 1) {
        clear_text();
        put_centre(2, "MAKE YOUR BOXER", 1);
        if (menu_sel) put_centre(17, "A: TO THE GYM", 0);
        else put_centre(17, "A: FIGHT", 0);
        bx[0].x = 80; bx[0].dir = 1;
        go(0, S_IDLE);
    }
    if (press & J_UP) { if (sel_row) sel_row--; else sel_row = 2; sfx(SFX_MOVE); }
    if (press & J_DOWN) { sel_row++; if (sel_row > 2) sel_row = 0; sfx(SFX_MOVE); }
    if (press & (u8)(J_LEFT | J_RIGHT)) {
        sfx(SFX_MOVE);
        if (sel_row == 0) {
            if (press & J_LEFT) { if (wclass) wclass--; else wclass = 2; }
            else { wclass++; if (wclass > 2) wclass = 0; }
        } else if (sel_row == 1) {
            if (press & J_LEFT) { if (tone_sel) tone_sel--; else tone_sel = N_TONES - 1; }
            else { tone_sel++; if (tone_sel >= N_TONES) tone_sel = 0; }
        } else if (!tutu) {
            if (press & J_LEFT) { if (col_sel) col_sel--; else col_sel = N_COLS - 1; }
            else { col_sel++; if (col_sel >= N_COLS) col_sel = 0; }
        }
    }
    for (y = 4; y < 10; y++) clear_row(y);
    put_centre(4, W_NAME[wclass], 0);
    put_text(4, 6, "SKIN TONE", 0);
    t[0] = (char)('1' + tone_sel); t[1] = 0;
    put_text(15, 6, t, 0);
    put_text(4, 8, "SHORTS", 0);
    if (tutu) put_text(11, 8, COL_NAME[C_PINK], 0);
    else put_text(11, 8, COL_NAME[col_sel], 0);
    put_text(1, (u8)(4 + (u16)sel_row * 2), "<", 0); put_text(18, (u8)(4 + (u16)sel_row * 2), ">", 0);
    bx[0].tone = tone_sel; bx[0].team = 0; bx[0].col = col_sel;
    if (tutu) bx[0].col = C_PINK;
    if (bx[0].bld != wclass) { bx[0].bld = wclass; bx[0].shown = 0xFFFFU; }
    load_boxer_pal(0);
    step_anim(0);
    if (mode_tk > 10 && (press & J_A)) {
        sfx(SFX_OK); opp = 0; mode_tk = 0;
        if (menu_sel) mode = G_GYM; else mode = G_LADDER;
    }
}

static void ladder_frame(void) {
    if (mode_tk == 1) {
        clear_text();
        put_centre(1, "TOURNAMENT", 0);
        put_centre(2, STAGE[opp], 1);
        put_centre(3, "VS", 0);
        put_centre(4, O_NAME[opp], 2);
        put_centre(5, O_STYLE[opp], 0);
        put_centre(6, B_NAME[O_BLD[opp]], 0);
        put_text(1, 8, "WATCH FOR", 0);
        put_text(11, 8, O_SIGNAME[opp] + 4, 2);
        put_centre(17, "PRESS A", 0);
        setup_boxer(0, tone_sel, 0, 0, wclass);
        setup_boxer(1, O_TONE[opp], 1, 1, O_BLD[opp]);
        set_pal(PAL1, 1, 0, COL_HUD[bx[0].col], 0x0101, 0x0000);
        set_pal(PAL1, 2, 0, COL_HUD[bx[1].col], 0x0101, 0x0000);
        reset_positions();
    }
    step_anim(0); step_anim(1);
    if (mode_tk > 20 && (press & J_A)) { sfx(SFX_OK); start_bout(); }
}

/* ---------------------------------------------------------------- the gym */
static void load_map(const u16 (*m)[20]) {
    u8 x, y;
    for (y = 0; y < 19; y++)
        for (x = 0; x < 20; x++) MAP2[(u16)y * 32 + x] = m[y][x];
}
#define PAL_PEOPLE() set_pal(SPAL, 2, 0, 0x08BF, 0x0EEE, 0x0222)
#define PAL_GIRL()   set_pal(SPAL, 2, 0, 0x08BF, 0x0EEE, 0x013B)
#define PAL_BAG()    set_pal(SPAL, 2, 0, 0x023D, 0x0128, 0x0A99)

static u8 bag_frame(void) {
    s16 d;
    /* angle in 1/16 degree -> the nearest of the rendered angles (-15..25 in 5s) */
    d = (s16)(sdiv(bag_a, 16) + 15 + 2);
    if (d < 0) d = 0;
    d = (s16)((u16)d / 5U);
    if (d > N_BAG - 1) d = N_BAG - 1;
    return (u8)d;
}

static void gym_hud(void) {
    char t[4];
    u16 v;
    put_bar(0, 0, bx[0].sta, 100, 3, 0);
    if (bx[0].meter >= 100 && ((u8)mode_tk & 8U)) put_bar(0, 1, bx[0].meter, 100, 3, 0);
    else put_bar(0, 1, bx[0].meter, 100, 0, 0);
    if (bx[0].meter >= 100) put_text(8, 1, "A+B", 0); else put_text(8, 1, "   ", 0);
    put_text(12, 0, "HITS", 0);
    v = gym_hits; if (v > 99) v = 99;
    num2(t, (u8)v); put_text(17, 0, t, 0);
    put_text(12, 1, "BEST", 0);
    v = gym_best; if (v > 99) v = 99;
    num2(t, (u8)v); put_text(17, 1, t, 0);
    clear_row(3);
    if (gym_combo > 1 && gym_last < 40) {
        put_text(6, 3, "COMBO", 0);
        v = gym_combo; if (v > 99) v = 99;
        num2(t, (u8)v); put_text(12, 3, t, 0);
    }
}

static void gym_frame(void) {
    const FRAME *fa;
    const FIG *fb;
    s16 gx0, gy0, gx1, gy1, bx0, by0, bx1, by1;
    if (mode_tk == 1) {
        clear_text();
        load_map(gym_map);
        PAL_BAG();
        setup_boxer(0, tone_sel, 0, 0, wclass);
        bx[0].x = 60; bx[0].dir = 1; bx[0].sub = 0;
        bx[1].x = BAG_X; bx[1].state = S_IDLE; bx[1].dir = -1;
        hide_boxer(1);
        go(0, S_IDLE);
        bag_a = 0; bag_v = 0;
        gym_hits = 0; gym_combo = 0; gym_best = 0; gym_last = 99;
        ref.st = RF_OFF; ref.shown = 0xFFFFU; ref.dir = 1;
        put_centre(18, "OPTION: EXIT", 0);
    }
    boxer_tick(0, pad, press);
    if (gym_last < 200) gym_last++;
    /* the bag: a damped pendulum */
    bag_v = (s16)(bag_v - sdiv(bag_a, 20));
    bag_v = (s16)(bag_v - sdiv(bag_v, 24));
    bag_a = (s16)(bag_a + sdiv(bag_v, 2));
    if (bag_a > 25 * 16) { bag_a = 25 * 16; bag_v = 0; }
    if (bag_a < -15 * 16) { bag_a = -15 * 16; bag_v = 0; }
    /* your punches on the bag */
    if (bx[0].state == S_PUNCH && !bx[0].hit_done) {
        fa = cur_frame(0);
        if (fa->flags & F_ACTIVE) {
            fb = &figs[FIG_BAG + bag_frame()];
            screen_box(0, fa->hit, &gx0, &gy0, &gx1, &gy1);
            bx0 = (s16)(BAG_X - BAG_X0 + fb->box[0]); bx1 = (s16)(BAG_X - BAG_X0 + fb->box[2]);
            by0 = (s16)(BAG_TOP + fb->box[1]); by1 = (s16)(BAG_TOP + fb->box[3]);
            if (overlap(gx0, gy0, gx1, gy1, bx0, by0, bx1, by1)) {
                bx[0].hit_done = 1;
                bag_v = (s16)(bag_v + (s16)P_SWING[bx[0].punch]);
                spark_x = (s16)(((gx0 + gx1) >> 1) - 4); spark_y = (s16)(((gy0 + gy1) >> 1) - 4);
                spark_t = 6;
                if (bx[0].punch == P_POWER) { spark_t = 16; sfx(SFX_HEAVY); }
                else {
                    if (bx[0].punch == P_JAB) sfx(SFX_JAB); else sfx(SFX_THUMP);
                    add_meter(0, 6);
                }
                gym_hits++;
                if (gym_last < 40) gym_combo++; else gym_combo = 1;
                if (gym_combo > gym_best) gym_best = gym_combo;
                gym_last = 0;
            }
        }
    }
    if (press & J_OPTION) {
        sfx(SFX_OK);
        load_map(bg_map);
        PAL_PEOPLE();
        hide_sprites(SPR_BOXER(1), BOX_POOL);
        bx[1].shown = 0xFFFFU; ref.shown = 0xFFFFU;
        mode = G_MENU; mode_tk = 0;
    }
}

/* ---------------------------------------------------------------- setup */
static void load_gfx(void) {
    u8 x, y, i;
    const char *fc;
    u16 k;
    InstallTileSetAt((const unsigned short (*)[8])ui_tiles, (u16)(N_UI * 8), UI_BASE);
    InstallTileSetAt((const unsigned short (*)[8])bg_tiles, (u16)(N_BG * 8), BG_BASE);
    InstallTileSetAt((const unsigned short (*)[8])fx_tiles, (u16)(N_FX * 8), FX_BASE);
    for (k = 0; k < 8; k++) TRAM[k] = 0;
    /* plane 2: the ring */
    set_pal(PAL2, 0, 0, 0x0A9B, 0x0434, 0x0868);     /* crowd */
    set_pal(PAL2, 1, 0, 0x0EEE, 0x0778, 0x022C);     /* ropes, posts */
    set_pal(PAL2, 2, 0, 0x0DDE, 0x0AAB, 0x022C);     /* canvas, apron */
    set_pal(PAL2, 3, 0, 0x0102, 0x0213, 0x0324);     /* dark stands */
    /* plane 1: text and bars */
    /* plane 1: colour 1 = text or bar fill, 2 = dark panel / empty bar, 3 = shadow / frame */
    set_pal(PAL1, 0, 0, 0x0FFF, 0x0101, 0x0000);
    set_pal(PAL1, 1, 0, 0x033F, 0x0101, 0x0000);     /* red */
    set_pal(PAL1, 2, 0, 0x0F63, 0x0101, 0x0000);     /* blue */
    set_pal(PAL1, 3, 0, 0x00D8, 0x0101, 0x0000);     /* stamina */
    /* sprites: 0 you, 1 him, 2 the referee and card girl (or the bag), 3 shadows and sparks */
    PAL_PEOPLE();
    set_pal(SPAL, 3, 0, 0x0213, 0x00EF, 0x0FFF);
    R_BGPAL = 0x0101;
    R_BGCTL = 0x80;
    for (y = 0; y < 32; y++)
        for (x = 0; x < 32; x++) {
            MAP2[(u16)y * 32 + x] = 0;
            MAP1[(u16)y * 32 + x] = (u16)(UI_BASE + T_BLANK);
        }
    load_map(bg_map);
    fc = FONT_CHARS;
    k = 0;
    for (i = 0; fc[i]; i++) if (fc[i] == ' ') k = i;
    for (i = 0; i < 64; i++) char_tile[i] = (u8)k;
    for (i = 0; fc[i]; i++) char_tile[((u8)fc[i] - 32) & 63] = i;
    for (i = 0; i < 64; i++) SPR_RAM[(u16)i * 4 + 1] = 0;
}

static void crowd(void) {
    /* the crowd bobs: swap the two crowd tiles every half second */
    u8 x, y;
    u16 a, b2, e, t;
    if (((u8)mode_tk & 31U) != 0 || mode == G_GYM) return;
    a = (u16)(BG_BASE + BG_CROWD_A); b2 = (u16)(BG_BASE + BG_CROWD_B);
    for (y = 3; y < 8; y++)
        for (x = 0; x < 20; x++) {
            e = MAP2[(u16)y * 32 + x];
            t = (u16)(e & 511U);
            if (t == a) MAP2[(u16)y * 32 + x] = (u16)((e & 0xFE00U) | b2);
            else if (t == b2) MAP2[(u16)y * 32 + x] = (u16)((e & 0xFE00U) | a);
        }
}

void main(void) {
    u8 vb, now, el, i;
    InitNGPC();
    CpuSpeed(0);                 /* full 6.144 MHz: don't trust the gear the BIOS left */
    SysSetSystemFont();
    ClearScreen(SCR_1_PLANE);
    ClearScreen(SCR_2_PLANE);
    rnd = 0xBEEFU;
    load_gfx();
    sound_init();
    wclass = 1; tone_sel = 2; col_sel = 0; opp = 0; round_no = 1; menu_sel = 0; sel_row = 0;
    ref.st = RF_OFF; ref.shown = 0xFFFFU; ref.buf = 0; girl_on = 0;
    bell_n = 0; bell_gap = 0; bell_clang = 0;
    tutu = 0; konami_k = 0;
    spark_t = 0; msg_t = 0; result = 0; bell_t = 0;
    for (i = 0; i < 2; i++) { bx[i].buf = 0; bx[i].shown = 0xFFFFU; bx[i].cpu = 0; }
    setup_boxer(0, 2, 0, 1, B_MIDDLE);
    setup_boxer(1, 4, 1, 1, B_MIDDLE);
    mode = G_TITLE; mode_tk = 0;
    prev = 0;
    vb = VBCounter;
    while (1) {
        while (VBCounter == vb) ;
        now = VBCounter;
        el = (u8)(now - vb);
        vb = now;
        if (el > 4) el = 4;
        bell_tick();
        sfx_flush();
        for (i = 0; i < el; i++) {
            pad = JOYPAD;
            press = (u8)(pad & (u8)~prev);
            prev = pad;
            rand16();
            mode_tk++;
            if (mode == G_TITLE) title_frame();
            else if (mode == G_SELECT) select_frame();
            else if (mode == G_LADDER) ladder_frame();
            else if (mode == G_FIGHT) fight_frame();
            else if (mode == G_BREAK) break_frame();
            else if (mode == G_RESULT) result_frame();
            else if (mode == G_MENU) menu_frame();
            else if (mode == G_GYM) gym_frame();
            if (spark_t) spark_t--;
        }
        crowd();
        /* draw */
        if (bx[0].state == S_PUNCH && (cur_frame(0)->flags & F_TELL)) flash_boxer_pal(0, (u8)(mode_tk & 4U));
        else load_boxer_pal(0);
        if (bx[1].state == S_PUNCH && (cur_frame(1)->flags & F_TELL)) flash_boxer_pal(1, (u8)(mode_tk & 4U));
        else load_boxer_pal(1);
        draw_boxer(0);
        if (mode == G_GYM) {
            /* the heavy bag borrows the second boxer's sprites and tiles */
            ref.fr = (u16)(FIG_BAG + bag_frame()); ref.dir = 1;
            draw_fig(SPR_BOXER(1), BOX_POOL, (u16)(BUF_BASE + BOX_POOL * 2U), &ref, BAG_X, BAG_TOP, BAG_X0, 2);
            SPR_RAM[(u16)(SPR_SHADOW + 2) * 4 + 1] = 0;
            SPR_RAM[(u16)(SPR_SHADOW + 3) * 4 + 1] = 0;
        } else if (mode == G_TITLE || mode == G_SELECT || mode == G_MENU) hide_boxer(1);
        else draw_boxer(1);
        if (spark_t) spr(SPR_SPARK, FX_BASE + FX_SPARK, spark_x, spark_y, 3, 0);
        else SPR_RAM[(u16)SPR_SPARK * 4 + 1] = 0;
        /* the referee, or the card girl walking in front of the ring */
        if (mode == G_FIGHT && girl_on) {
            ref.fr = (u16)(FIG_GIRL + (u16)(round_no - 1) * 2U + (u16)(((u16)girl_x2 >> 4) & 1U));
            ref.dir = 1;
            PAL_GIRL();
            draw_fig(SPR_FIG, 13, FIG_BUF, &ref, sdiv(girl_x2, 2), (s16)(146 - FIG_H), FIG_HIPX, 2);
        } else if ((mode == G_FIGHT || mode == G_RESULT) && ref.st != RF_OFF) {
            PAL_PEOPLE();
            draw_fig(SPR_FIG, 13, FIG_BUF, &ref, ref.x, (s16)(FEET + 2 - FIG_H), FIG_HIPX, 2);
        } else hide_sprites(SPR_FIG, 13);
        if (mode == G_FIGHT || mode == G_BREAK || mode == G_RESULT) hud();
        if (mode == G_GYM) gym_hud();
    }
}
