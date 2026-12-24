/* sim-only, appended to main.c */
u8 dbg_mode(void) { return mode; }
void dbg_state(char *b) {
    sprintf(b, "mode%u opp%u R%u t%2u | red x%3d st%u hp%3u sta%3u kd%u hits%3u | blue x%3d st%u hp%3u sta%3u kd%u hits%3u | score %u-%u res%02x | m%u ref%u@%d girl%d an%u,%u",
        mode, opp, round_no, sec_left, bx[0].x, bx[0].state, bx[0].hp, bx[0].sta, bx[0].kd, bx[0].landed,
        bx[1].x, bx[1].state, bx[1].hp, bx[1].sta, bx[1].kd, bx[1].landed, score_r[0], score_r[1], result, bx[0].meter, ref.st, ref.x, girl_on ? sdiv(girl_x2, 2) : -99, bx[0].anim, bx[1].anim);
}
/* a simple bot for the red corner */
int dbg_auto_pad(int vb) {
    int dist = bx[1].x - bx[0].x, pad = 0;
    static int cool;
    static int pm = -1;
    if (getenv("OPP") && mode == G_LADDER) opp = (u8)atoi(getenv("OPP"));
    if (mode == G_RESULT && pm != G_RESULT)
        printf("BOUT opp %d %s %s r%d hp %d-%d\n", opp, (result & 1) ? "LOSS" : "WIN", (result & 0x80) ? "points" : "stoppage", round_no, bx[0].hp, bx[1].hp);
    pm = mode;
    if (getenv("TRAIN") && mode == G_MENU) menu_sel = 1;
    if (mode == G_GYM) {
        if (getenv("GYMSECS") && vb > atoi(getenv("GYMSECS")) * 60) return (vb % 40 < 3) ? J_OPTION : 0;
        if (bx[0].x < 84) return J_RIGHT;
        if (bx[0].meter >= 100) return (vb & 1) ? J_A | J_B : 0;
        if (cool) { cool--; return 0; }
        switch (rand() % 4) { case 0: cool = 10; return J_A; case 1: cool = 14; return J_B; case 2: cool = 16; return J_UP | J_B; default: return 0; }
    }
    if (mode != G_FIGHT) return (vb % 40 < 3) ? J_A : 0;
    if (getenv("PASSIVE")) { if (bx[0].state == S_DOWN) return (vb & 1) ? J_A : 0; if (dist > 24) return J_RIGHT; if (bx[1].state == S_PUNCH && bx[1].fr < 2 && (rand() & 1)) return J_LEFT; return 0; }
    if (cool) { cool--; return 0; }
    if (bx[1].state == S_PUNCH && bx[1].fr < 2 && dist < 32 && (rand() & 3) == 0) return J_LEFT;
    if (bx[0].state == S_DOWN) return (vb & 1) ? J_A : 0;
    if (bx[0].meter >= 100 && dist < 30) return (vb & 1) ? (J_A | J_B) : 0;
    if (bx[1].state == S_DAZED) { cool = 6; return (rand() & 1) ? J_B : J_A; }
    /* the tell: duck the haymaker, block the rest */
    if (getenv("READ") && bx[1].state == S_PUNCH && bx[1].punch == P_SIG) return (opp == 1) ? J_DOWN : J_LEFT;
    if (dist > 26) return J_RIGHT;
    if (bx[1].state == S_DUCK && (rand() & 1)) { cool = 6; return J_UP | J_B; }
    switch (rand() % 6) {
    case 0: case 1: cool = 8; return J_A;
    case 2: cool = 10; return J_B;
    case 3: cool = 12; return J_UP | J_B;
    case 4: return J_LEFT;
    default: return 0;
    }
    return pad;
}
/* AI pace probe: punches the CPU starts, and its longest gap between punches while in range */
static int ap_n, ap_frames, ap_gap, ap_maxgap, ap_prev;
void dbg_pace(void) {
    int dist;
    if (mode != G_FIGHT) return;
    dist = bx[1].x - bx[0].x; if (dist < 0) dist = -dist;
    ap_frames++;
    if (bx[1].state == S_PUNCH && ap_prev != S_PUNCH) { ap_n++; ap_gap = 0; }
    else if (dist <= O_RANGE[opp] + 6 && bx[0].state != S_DOWN && bx[1].state != S_DOWN) { ap_gap++; if (ap_gap > ap_maxgap) ap_maxgap = ap_gap; }
    ap_prev = bx[1].state;
}
void dbg_pace_report(void) {
    if (ap_frames) printf("PACE opp %d punches/min %.1f longest wait in range %.1fs\n", opp, ap_n * 3600.0 / ap_frames, ap_maxgap / 60.0);
}
static int wst[16], wdist[8];
void dbg_waitprobe(void) {
    int dist;
    if (mode != G_FIGHT || ap_gap < 60) return;
    dist = bx[1].x - bx[0].x; if (dist < 0) dist = -dist;
    wst[bx[1].state & 15]++; wdist[dist / 8 > 7 ? 7 : dist / 8]++;
}
void dbg_wait_report(void) { int k; printf("WAITSTATES"); for (k = 0; k < 16; k++) if (wst[k]) printf(" s%d:%d", k, wst[k]); printf(" | dist/8"); for (k = 0; k < 8; k++) printf(" %d", wdist[k]); printf(" | cpu_wait %u ai_t %u sta %u\n", cpu_wait, bx[1].ai_t, bx[1].sta); }
static int dp_n, dp_f, dp_prev;
void dbg_desp(void) {
    if (mode != G_FIGHT || bx[1].state == S_DOWN || bx[1].state == S_GETUP || bx[0].state == S_DOWN) return;
    if ((unsigned)bx[1].hp * 10U > bx[1].hpmax) { dp_prev = bx[1].state; return; }
    dp_f++; if (bx[1].state == S_PUNCH && dp_prev != S_PUNCH) dp_n++; dp_prev = bx[1].state;
}
void dbg_desp_report(void) { if (dp_f) printf("LAST10 opp %d punches/min %.1f over %.1fs\n", opp, dp_n * 3600.0 / dp_f, dp_f / 60.0); }
