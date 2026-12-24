/* scenario: AUTO=1 lets a bot box for red. PLAN="frames:buttons;..." scripts the pad (A B U D L R O).
   EVERY=n saves a frame every n V-blanks, AT=n saves one; LOGN=n logs; SECS=n stops. */
#include "shim/library.h"
#include <string.h>
extern void dbg_state(char *b); extern int dbg_auto_pad(int vb); extern void dbg_pace(void); extern void dbg_pace_report(void); extern void dbg_waitprobe(void); extern void dbg_wait_report(void); extern void dbg_desp(void); extern void dbg_desp_report(void);
int scenario_end = 1000000;
static int plan_f[256], plan_b[256], nplan, plan_i, plan_t0, every, inited;
static int env(const char *n, int d) { const char *e = getenv(n); return e ? atoi(e) : d; }
static void init(void) {
    char b[4096], *t, *u;
    if (inited) return; inited = 1;
    every = env("EVERY", 0);
    if (getenv("PLAN")) { strcpy(b, getenv("PLAN"));
        for (t = strtok_r(b, ";", &u); t; t = strtok_r(0, ";", &u)) { char bb[16] = ""; int k = 0; sscanf(t, "%d:%15s", &plan_f[nplan], bb);
            for (; bb[k]; k++) plan_b[nplan] |= bb[k]=='A'?J_A:bb[k]=='B'?J_B:bb[k]=='U'?J_UP:bb[k]=='D'?J_DOWN:bb[k]=='L'?J_LEFT:bb[k]=='R'?J_RIGHT:bb[k]=='O'?J_OPTION:0;
            nplan++; } }
}
int scenario_frame(int vb) { return (every && vb % every == 0) || vb == env("AT", -1); }
void scenario_tick(int vb) {
    char b[512];
    init();
    if (vb % env("LOGN", 60) == 0) { dbg_state(b); printf("vb %6d %s\n", vb, b); }
    dbg_pace(); dbg_waitprobe(); dbg_desp();
    if (vb >= env("SECS", 20) * 60) { scenario_end = vb; dbg_pace_report(); dbg_wait_report(); dbg_desp_report(); }
}
int script_pad(int vb) {
    int f;
    init();
    if (env("AUTO", 0)) return dbg_auto_pad(vb);
    if (!nplan) return 0;
    f = vb;
    while (plan_i < nplan && f - plan_t0 >= plan_f[plan_i]) { plan_t0 += plan_f[plan_i]; plan_i++; }
    if (plan_i >= nplan) return 0;
    return plan_b[plan_i];
}
