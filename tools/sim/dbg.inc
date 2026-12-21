/* sim-only, appended to main.c */
u8 dbg_mode(void) { return mode; }
void dbg_state(char *b) {
    sprintf(b, "mode%u opp%u R%u t%2u | red x%3d st%u hp%3u sta%3u kd%u hits%3u | blue x%3d st%u hp%3u sta%3u kd%u hits%3u | score %u-%u res%02x",
        mode, opp, round_no, sec_left, bx[0].x, bx[0].state, bx[0].hp, bx[0].sta, bx[0].kd, bx[0].landed,
        bx[1].x, bx[1].state, bx[1].hp, bx[1].sta, bx[1].kd, bx[1].landed, score_r[0], score_r[1], result);
}
/* a simple bot for the red corner */
int dbg_auto_pad(int vb) {
    int dist = bx[1].x - bx[0].x, pad = 0;
    static int cool;
    if (mode != G_FIGHT) return (vb % 40 < 3) ? J_A : 0;
    if (cool) { cool--; return 0; }
    if (bx[1].state == S_PUNCH && bx[1].fr < 2 && dist < 32 && (rand() & 3) == 0) return J_LEFT;
    if (bx[0].state == S_DOWN) return (vb & 1) ? J_A : 0;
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
