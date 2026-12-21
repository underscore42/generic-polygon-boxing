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
 *   A or B     on the canvas: mash to get up
 *
 * One player, red, through a four-bout knockout tournament (round of 16,
 * quarter-final, semi-final, final) against blue opponents in your weight
 * class. Pick a weight class (which changes the body, rendered separately)
 * and a skin tone before the first bout.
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
#define BUF_BASE  104          /* 2 boxers x 2 buffers x 24 tiles = 104..199 */

/* sprites */
#define SPR_BOXER(i)  ((u8)((i) * 24))
#define SPR_SHADOW    48
#define SPR_SPARK     52

#define FEET      128          /* screen y of the boxers' feet */
#define HIPX      10           /* hip position across a frame (from mkboxer.py) */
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

/* punches */
#define P_JAB     0
#define P_HOOK    1
#define P_UPPER   2

/* game modes */
#define G_TITLE   0
#define G_SELECT  1
#define G_LADDER  2
#define G_FIGHT   3
#define G_BREAK   4
#define G_RESULT  5

typedef struct {
    s16 x;              /* hip, screen pixels */
    s16 sub;            /* sub-pixel position, 1/16 px */
    s8  dir;            /* 1 = faces right, -1 = faces left */
    u8  state, anim, fr, t, punch, hit_done;
    u8  hp, hpmax, sta, kd, power, speed;
    u8  buf, cpu, tone, team, bld;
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
static u8 mode, round_no, opp, wclass, tone_sel, msg_t, spark_t, result, bell_t;
static u8 sec_left;
static u16 sec_t, mode_tk;
static s16 spark_x, spark_y;
static u16 rnd;
static u8 pad, prev, press;
static u8 char_tile[64];
static u16 score_r[2];

/* weight classes: health, power (/20), speed (hold x /4), step (1/16 px) */
static const u8 W_HP[3]    = { 80, 100, 130 };
static const u8 W_POWER[3] = { 16, 20, 27 };
static const u8 W_SPEED[3] = { 3, 4, 5 };
static const u8 W_STEP[3]  = { 22, 16, 12 };
static const char * const W_NAME[3] = { "LIGHTWEIGHT", "MIDDLEWEIGHT", "HEAVYWEIGHT" };

/* punches: damage, stamina cost, animation */
static const u8 P_DMG[3]  = { 4, 9, 14 };
static const u8 P_COST[3] = { 3, 6, 9 };
static const u8 P_ANIM[3] = { A_JAB, A_HOOK, A_UPPER };

/* the ladder: name, style line, skin tone, AI: preferred range, attack
   chance (/256 per decision), jab/hook/upper weights, block and duck
   chance when you punch, reaction delay (frames) */
static const char * const STAGE[N_OPP] = { "ROUND OF 16", "QUARTER-FINAL", "SEMI-FINAL", "THE FINAL" };
static const char * const O_NAME[N_OPP]  = { "KID COMET", "BIG RUCK", "IRONSIDES", "THE CHAMPION" };
static const char * const O_STYLE[N_OPP] = { "QUICK JABBER", "BIG HOOKS", "BLOCK AND COUNTER", "PATIENT AND SHARP" };
static const u8 O_TONE[N_OPP]   = { 1, 4, 2, 5 };
static const u8 O_RANGE[N_OPP]  = { 26, 21, 24, 27 };
static const u8 O_ATTACK[N_OPP] = { 120, 110, 90, 130 };
static const u8 O_JAB[N_OPP]    = { 70, 30, 50, 55 };
static const u8 O_HOOK[N_OPP]   = { 20, 55, 30, 25 };
static const u8 O_BLOCK[N_OPP]  = { 60, 40, 150, 110 };
static const u8 O_DUCK[N_OPP]   = { 50, 20, 30, 70 };
static const u8 O_REACT[N_OPP]  = { 10, 12, 8, 6 };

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
    u16 team;
    t = skin_tones[bx[i].tone];
    team = 0x022F;                       /* red */
    if (bx[i].team) team = 0x0F52;       /* blue */
    set_pal(SPAL, i, 0, t[0], t[1], team);
}

static void hide_boxer(u8 i) {
    u8 s, n;
    for (s = 0; s < 24; s++) {
        n = (u8)(SPR_BOXER(i) + s);
        SPR_RAM[(u16)n * 4 + 1] = 0;
    }
    SPR_RAM[(u16)(SPR_SHADOW + i * 2) * 4 + 1] = 0;
    SPR_RAM[(u16)(SPR_SHADOW + i * 2 + 1) * 4 + 1] = 0;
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
    u8 n, c, r, k;
    u16 *dst;
    const u16 *src;
    b = &bx[i];
    fi = (u16)(anims[b->anim].start + b->fr);
    f = &build_frames[b->bld][fi];
    base = (u16)(BUF_BASE + (u16)i * 48U + (u16)b->buf * 24U);
    if (fi != b->shown) {
        b->buf = (u8)(b->buf ^ 1U);
        base = (u16)(BUF_BASE + (u16)i * 48U + (u16)b->buf * 24U);
        for (s = 0; s < 24; s++) {
            t = f->slot[s];
            if (t == SLOT_EMPTY) continue;
            dst = TRAM + (base + s) * 8U;
            src = boxer_tiles[t];
            for (k = 0; k < 8; k++) dst[k] = src[k];
        }
        b->shown = fi;
    }
    sy = (s16)(FEET - FRAME_H);
    for (s = 0; s < 24; s++) {
        n = (u8)(SPR_BOXER(i) + s);
        c = (u8)(s & 3U); r = (u8)(s >> 2);
        if (f->slot[s] == SLOT_EMPTY) { SPR_RAM[(u16)n * 4 + 1] = 0; continue; }
        if (b->dir > 0) sx = (s16)(b->x - HIPX + (s16)c * 8);
        else sx = (s16)(b->x + HIPX - (s16)c * 8 - 7);
        if (b->dir > 0) spr(n, (u16)(base + s), sx, (s16)(sy + (s16)r * 8), i, 0);
        else spr(n, (u16)(base + s), sx, (s16)(sy + (s16)r * 8), i, 0x80U);
    }
    /* shadow under the feet */
    spr((u8)(SPR_SHADOW + i * 2), FX_BASE + FX_SHADOW_L, (s16)(b->x - 6), (s16)(FEET - 5), 3, 0);
    spr((u8)(SPR_SHADOW + i * 2 + 1), FX_BASE + FX_SHADOW_R, (s16)(b->x + 2), (s16)(FEET - 5), 3, 0);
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
}

static void throw_punch(u8 i, u8 p) {
    BOXER *b;
    b = &bx[i];
    if (b->sta < P_COST[p]) b->sta = 0; else b->sta = (u8)(b->sta - P_COST[p]);
    b->punch = p; b->hit_done = 0; b->state = S_PUNCH;
    set_anim(i, P_ANIM[p]);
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

static void knockdown(u8 d) {
    BOXER *b;
    b = &bx[d];
    b->hp = 0; b->kd++;
    b->count = 0; b->count_t = 0; b->mash = 0;
    /* the CPU decides now when it will beat the count (10 = it won't) */
    b->getup_at = (u8)(3 + b->kd * 2 + (rand8() & 3U));
    go(d, S_DOWN);
    sfx(SFX_FINISH);
}

static void check_hit(u8 a) {
    BOXER *A, *D;
    const FRAME *fa, *fd;
    s16 gx0, gy0, gx1, gy1, hx0, hy0, hx1, hy1, ox0, oy0, ox1, oy1;
    u8 d, hit, counter;
    u16 dmg;
    A = &bx[a]; d = (u8)(a ^ 1U); D = &bx[d];
    if (A->state != S_PUNCH || A->hit_done) return;
    fa = cur_frame(a);
    if (!(fa->flags & F_ACTIVE)) return;
    fd = cur_frame(d);
    if (fd->flags & F_NOHIT) return;
    screen_box(a, fa->hit, &gx0, &gy0, &gx1, &gy1);
    screen_box(d, fd->head, &hx0, &hy0, &hx1, &hy1);
    screen_box(d, fd->body, &ox0, &oy0, &ox1, &oy1);
    hit = 0;
    if (overlap(gx0, gy0, gx1, gy1, hx0, hy0, hx1, hy1)) hit = 1;
    else if (overlap(gx0, gy0, gx1, gy1, ox0, oy0, ox1, oy1)) hit = 2;
    if (!hit) return;
    A->hit_done = 1;
    spark_x = (s16)(((gx0 + gx1) >> 1) - 4); spark_y = (s16)(((gy0 + gy1) >> 1) - 4);
    if (D->state == S_BLOCK) {
        /* blocked: a little chip damage, both pushed apart */
        if (D->hp > 1) D->hp--;
        if (D->dir > 0) { D->sub = (s16)(D->sub - 48); move_x(d, 0); } else { D->sub = (s16)(D->sub + 48); move_x(d, 0); }
        sfx(SFX_BUMP);
        spark_t = 3;
        return;
    }
    counter = 0;
    if (D->state == S_PUNCH) counter = 1;
    dmg = (u16)(((u16)P_DMG[A->punch] * A->power) / 20U);
    if (A->sta < 25) dmg = (u16)((dmg * 3U) >> 2);
    if (hit == 2) dmg = (u16)((dmg * 3U) >> 2);       /* body shots do a bit less */
    if (counter) dmg = (u16)(dmg << 1);
    if (dmg == 0) dmg = 1;
    A->landed++; A->dmg_round = (u16)(A->dmg_round + dmg);
    spark_t = 6;
    if (counter) spark_t = 12;
    if (dmg >= D->hp) { knockdown(d); return; }
    D->hp = (u8)(D->hp - dmg);
    D->stun = 0;
    go(d, S_HIT);
    if (D->dir > 0) D->sub = (s16)(D->sub - 64); else D->sub = (s16)(D->sub + 64);
    move_x(d, 0);
    sfx(SFX_HIT);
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
        b->state == S_WIN || b->state == S_LOSE) return;
    if (o->state == S_DOWN || o->state == S_GETUP) {
        /* neutral corner: no punching a boxer who is down */
        if (b->state != S_IDLE) go(i, S_IDLE);
        return;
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
        if (held & J_RIGHT) move_x(i, (s16)W_STEP[wclass]);
        else move_x(i, (s16)(0 - (s16)W_STEP[wclass]));
        return;
    }
    if (b->state != S_IDLE) go(i, S_IDLE);
    (void)dummy;
}

/* the CPU decides what to press */
static u8 cpu_held, cpu_hit;
static void cpu_think(u8 i) {
    BOXER *b, *o;
    s16 dist;
    u8 r;
    const FRAME *fo;
    b = &bx[i]; o = &bx[i ^ 1U];
    cpu_hit = 0;
    dist = absv((s16)(o->x - b->x));
    /* keep blocking or ducking for a moment once started */
    if (b->ai_hold) {
        b->ai_hold--;
        return;
    }
    cpu_held = 0;
    if (b->ai_t) { b->ai_t--; return; }
    b->ai_t = O_REACT[opp];
    if (b->state == S_PUNCH || b->state == S_HIT || b->state == S_DOWN || b->state == S_GETUP) return;
    fo = cur_frame((u8)(i ^ 1U));
    /* you're winding up a punch: block or duck */
    if (o->state == S_PUNCH && !(fo->flags & F_ACTIVE) && o->fr < 2 && dist < 34) {
        r = rand8();
        if (r < O_BLOCK[opp]) { cpu_held = away(i); b->ai_hold = 14; return; }
        if (r < (u8)(O_BLOCK[opp] + O_DUCK[opp]) && o->punch != P_UPPER) { cpu_held = J_DOWN; b->ai_hold = 14; return; }
    }
    /* you're ducking and close: uppercut */
    if (o->state == S_DUCK && dist < 28 && rand8() < 160) { cpu_hit = J_B; cpu_held = J_UP; return; }
    /* you missed: counter with a hook */
    if (o->state == S_PUNCH && o->hit_done == 0 && o->fr >= 3 && dist < 30 && rand8() < 140) { cpu_hit = J_B; return; }
    /* range */
    if (dist > (s16)O_RANGE[opp] + 4) { cpu_held = toward(i); b->ai_t = 4; return; }
    if (dist < (s16)O_RANGE[opp] - 6 && rand8() < 90) { cpu_held = away(i); b->ai_t = 6; return; }
    /* attack */
    if (b->sta > 12 && rand8() < O_ATTACK[opp]) {
        r = rand8();
        if (r < O_JAB[opp]) cpu_hit = J_A;
        else if (r < (u8)(O_JAB[opp] + O_HOOK[opp])) cpu_hit = J_B;
        else { cpu_hit = J_B; cpu_held = J_UP; }
    }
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
            go(i, S_IDLE);
        }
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
        /* the count: one a second once he's on the canvas */
        if (done) {
            b->count_t++;
            if (b->count_t >= 60) {
                b->count_t = 0; b->count++;
                sfx(SFX_MOVE);
            }
            if (hit & (J_A | J_B)) b->mash++;
            if (mode != G_FIGHT) break;
            if (b->count >= 10 || b->kd >= 3) { result = (u8)(i ^ 1U); mode = G_RESULT; mode_tk = 0; }
            else if (b->cpu && b->count >= b->getup_at) go(i, S_GETUP);
            else if (!b->cpu && b->mash >= (u8)(6 + b->kd * 5) && b->count >= 2) go(i, S_GETUP);
        }
        break;
    case S_GETUP:
        if (done) {
            b->hp = (u8)((b->hpmax * (u8)(4 - b->kd)) >> 3);
            go(i, S_IDLE);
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

static void setup_boxer(u8 i, u8 tone, u8 team, u8 cpu) {
    BOXER *b;
    b = &bx[i];
    b->tone = tone; b->team = team; b->cpu = cpu;
    b->hpmax = W_HP[wclass]; b->hp = b->hpmax; b->sta = 100;
    b->power = W_POWER[wclass]; b->speed = W_SPEED[wclass]; b->bld = wclass;
    b->kd = 0; b->landed = 0; b->dmg_round = 0;
    b->ai_t = 30; b->ai_hold = 0; b->buf = 0; b->shown = 0xFFFFU;
    load_boxer_pal(i);
}

static void hud(void) {
    char t[4];
    put_bar(0, 0, bx[0].hp, bx[0].hpmax, 1, 0);
    put_bar(12, 0, bx[1].hp, bx[1].hpmax, 2, 1);
    put_bar(0, 1, bx[0].sta, 100, 3, 0);
    put_bar(12, 1, bx[1].sta, 100, 3, 1);
    t[0] = 'R'; t[1] = (char)('0' + round_no); t[2] = 0;
    put_text(9, 0, t, 0);
    num2(t, sec_left);
    put_text(9, 1, t, 0);
}

static void start_round(void) {
    u8 i;
    reset_positions();
    for (i = 0; i < 2; i++) { bx[i].kd = 0; bx[i].dmg_round = 0; }
    sec_left = ROUND_SECS; sec_t = 0;
    clear_text();
    bell_t = 60;
    mode = G_FIGHT; mode_tk = 0;
    sfx(SFX_LAP);
}

static void start_bout(void) {
    setup_boxer(0, tone_sel, 0, 0);
    setup_boxer(1, O_TONE[opp], 1, 1);
    score_r[0] = 0; score_r[1] = 0;
    round_no = 1;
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
        }
        boxer_tick(0, 0, 0); boxer_tick(1, 0, 0);
        return;
    }
    /* player */
    boxer_tick(0, pad, press);
    /* CPU */
    cpu_think(1);
    boxer_tick(1, cpu_held, cpu_hit);
    check_hit(0);
    check_hit(1);
    if (mode != G_FIGHT) return;
    /* the count on screen */
    clear_row(4);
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
                sfx(SFX_LAP);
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
        sfx(SFX_FINISH);
    }
    boxer_tick(0, 0, 0); boxer_tick(1, 0, 0);
    if (mode_tk > 120 && (press & J_A)) {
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
        setup_boxer(0, 2, 0, 1);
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
    if (mode_tk > 30 && (press & J_A)) { sfx(SFX_OK); mode = G_SELECT; mode_tk = 0; }
}

static void select_frame(void) {
    char t[4];
    if (mode_tk == 1) {
        clear_text();
        put_centre(2, "MAKE YOUR BOXER", 1);
        put_centre(17, "A: FIGHT", 0);
        bx[0].x = 80; bx[0].dir = 1;
        go(0, S_IDLE);
    }
    if (press & J_LEFT) { if (wclass) wclass--; else wclass = 2; sfx(SFX_MOVE); }
    if (press & J_RIGHT) { wclass++; if (wclass > 2) wclass = 0; sfx(SFX_MOVE); }
    if (press & J_UP) { if (tone_sel) tone_sel--; else tone_sel = N_TONES - 1; sfx(SFX_MOVE); }
    if (press & J_DOWN) { tone_sel++; if (tone_sel >= N_TONES) tone_sel = 0; sfx(SFX_MOVE); }
    clear_row(4); clear_row(5);
    put_text(1, 4, "<", 0); put_centre(4, W_NAME[wclass], 0); put_text(18, 4, ">", 0);
    put_text(4, 5, "SKIN TONE", 0);
    t[0] = (char)('1' + tone_sel); t[1] = 0;
    put_text(14, 5, t, 0);
    bx[0].tone = tone_sel; bx[0].team = 0;
    if (bx[0].bld != wclass) { bx[0].bld = wclass; bx[0].shown = 0xFFFFU; }
    load_boxer_pal(0);
    step_anim(0);
    if (mode_tk > 10 && (press & J_A)) { sfx(SFX_OK); opp = 0; mode = G_LADDER; mode_tk = 0; }
}

static void ladder_frame(void) {
    if (mode_tk == 1) {
        clear_text();
        put_centre(2, "TOURNAMENT", 0);
        put_centre(3, STAGE[opp], 1);
        put_centre(5, "VS", 0);
        put_centre(6, O_NAME[opp], 2);
        put_centre(7, O_STYLE[opp], 0);
        put_centre(17, "PRESS A", 0);
        setup_boxer(0, tone_sel, 0, 0);
        setup_boxer(1, O_TONE[opp], 1, 1);
        reset_positions();
    }
    step_anim(0); step_anim(1);
    if (mode_tk > 20 && (press & J_A)) { sfx(SFX_OK); start_bout(); }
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
    /* sprites: 0 red boxer, 1 blue boxer, 2 sparks, 3 shadows */
    set_pal(SPAL, 2, 0, 0x0FFF, 0x00EF, 0x007F);
    set_pal(SPAL, 3, 0, 0x0213, 0x0213, 0x0213);
    R_BGPAL = 0x0101;
    R_BGCTL = 0x80;
    for (y = 0; y < 32; y++)
        for (x = 0; x < 32; x++) {
            if (y < 19 && x < 20) MAP2[(u16)y * 32 + x] = bg_map[y][x];
            else MAP2[(u16)y * 32 + x] = 0;
            MAP1[(u16)y * 32 + x] = (u16)(UI_BASE + T_BLANK);
        }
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
    if (((u8)mode_tk & 31U) != 0) return;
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
    SysSetSystemFont();
    ClearScreen(SCR_1_PLANE);
    ClearScreen(SCR_2_PLANE);
    rnd = 0xBEEFU;
    load_gfx();
    sound_init();
    wclass = 1; tone_sel = 2; opp = 0; round_no = 1;
    spark_t = 0; msg_t = 0; result = 0; bell_t = 0;
    for (i = 0; i < 2; i++) { bx[i].buf = 0; bx[i].shown = 0xFFFFU; bx[i].cpu = 0; }
    setup_boxer(0, 2, 0, 1);
    setup_boxer(1, 4, 1, 1);
    mode = G_TITLE; mode_tk = 0;
    prev = 0;
    vb = VBCounter;
    while (1) {
        while (VBCounter == vb) ;
        now = VBCounter;
        el = (u8)(now - vb);
        vb = now;
        if (el > 4) el = 4;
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
            if (spark_t) spark_t--;
        }
        crowd();
        /* draw */
        draw_boxer(0);
        if (mode == G_TITLE || mode == G_SELECT) hide_boxer(1);
        else draw_boxer(1);
        if (spark_t) spr(SPR_SPARK, FX_BASE + FX_SPARK, spark_x, spark_y, 2, 0);
        else SPR_RAM[(u16)SPR_SPARK * 4 + 1] = 0;
        if (mode == G_FIGHT || mode == G_BREAK || mode == G_RESULT) hud();
    }
}
