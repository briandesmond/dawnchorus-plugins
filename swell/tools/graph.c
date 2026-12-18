/* The graph draws what the engine plays.
 *
 * The editor's sequence graph is a second implementation of the engine's note
 * choice, in JavaScript. When the two drift apart, the graph shows notes the
 * plugin does not play, and nothing else notices. This plays a spread of
 * random settings (Hits, Mutes, Shifts, Octaves, Spread, pattern) through the
 * engine, asks the real ui.html (headless Chrome, seabed/tools/inpage) what it
 * draws for the same settings, and requires every step inside the loop to
 * agree, at Steps 32 and 16 (past Steps the graph greys the columns out).
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "harness.h"
#include "../../seabed/tools/inpage.h"

#define N_CFG 100
static int cfg[N_CFG][10];

/* Deterministic, so a failure names a setting that fails again. */
static unsigned lcg = 12345u;
static int pick(int lo, int hi){ lcg = lcg * 1103515245u + 12345u; return lo + (int)((lcg >> 8) % (unsigned)(hi - lo + 1)); }

static void engineRow(const char* path, const int* c, int steps, char* out, size_t n){
  const double R = 0.125;
  hz_shutdown(); hz_boot(path); hz_clear_events();
  hz_param(HZ_ANCHOR_ON, 0); hz_param(HZ_STEPS, steps); hz_param(HZ_HUMANIZE, 0);
  hz_param(HZ_SHAPE, c[0]); hz_param(HZ_WAVE_STEPS, c[1] / 32.0); hz_param(HZ_MUTES, c[2] / 100.0);
  hz_param(HZ_SHIFT_HIGH, c[3]); hz_param(HZ_SHIFT_MID, c[6]); hz_param(HZ_SHIFT_LOW, c[7]);
  hz_param(HZ_SHIFT_ANCHOR, c[8]); hz_param(HZ_ANCHOR_ON, 1); hz_param(HZ_ANCHOR_PATTERN, c[0]);
  hz_param(HZ_OCTAVES, c[4]); hz_param(HZ_SPREAD, c[5] / 100.0);
  hz_param(HZ_AMOUNT, c[9]);
  hz_note_on(60); hz_note_on(64); hz_note_on(67);
  hz_run_steps(32, R);
  int k[32], a[32];
  for (int i = 0; i < 32; i++){ k[i] = -1; a[i] = 0; }
  int dryVel = (int)lround(101.0 * (100 - c[9]) / 100.0); if (dryVel < 1) dryVel = 1;
  const double sps = hz_sps(R);
  for (int i = 0; i < hz_nev; i++){
    /* The held chord (played at 101), passed through as Amount's dry half
       at the rest of the velocity. The graph draws Swell's own notes. */
    if (!hz_ev[i].on || (c[9] < 100 && hz_ev[i].vel == dryVel)) continue;
    const long st = (long)(hz_ev[i].at / sps);
    if (st < 0 || st >= 32) continue;
    if (hz_ev[i].key == 60) a[st] = 1;
    else if (hz_ev[i].key > k[st]) k[st] = hz_ev[i].key;
  }
  size_t at = 0;
  for (int i = 0; i < 32; i++) at += snprintf(out + at, n - at, "%d ", k[i]);
  for (int i = 0; i < 32; i++) at += snprintf(out + at, n - at, "%d", a[i]);
}

/* Same notes in the first `steps` columns? Rows are 32 keys then 32 anchor flags. */
static int sameInLoop(const char* a, const char* b, int steps){
  int ka[32], kb[32]; char fa[40] = "", fb[40] = "";
  int na = 0, nb = 0, off;
  const char* p = a;
  while (na < 32 && sscanf(p, "%d%n", &ka[na], &off) == 1){ p += off; na++; }
  sscanf(p, "%39s", fa);
  p = b;
  while (nb < 32 && sscanf(p, "%d%n", &kb[nb], &off) == 1){ p += off; nb++; }
  sscanf(p, "%39s", fb);
  if (na != 32 || nb != 32 || strlen(fa) != 32 || strlen(fb) != 32) return 0;
  for (int i = 0; i < steps; i++) if (ka[i] != kb[i] || fa[i] != fb[i]) return 0;
  return 1;
}

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: graph <Swell binary>\n"); return 2; }
  for (int i = 0; i < N_CFG; i++){
    cfg[i][0] = pick(0, 47);  cfg[i][1] = pick(1, 32);  cfg[i][2] = pick(0, 70);
    cfg[i][3] = pick(-16, 16); cfg[i][4] = pick(0, 2);  cfg[i][5] = pick(0, 100);
    cfg[i][6] = pick(-16, 16); cfg[i][7] = pick(-16, 16); cfg[i][8] = pick(-16, 16);
    cfg[i][9] = i % 2 ? pick(0, 100) : 100;   /* Mix Amount on half of them */
  }
  const int stepsList[2] = { 32, 16 };
  for (int s = 0; s < 2; s++){
    const int steps = stepsList[s];
    static char input[N_CFG * 64 + 64];
    size_t at = snprintf(input, sizeof input, "{\"steps\":%d,\"cfgs\":[", steps);
    for (int i = 0; i < N_CFG; i++){
      at += snprintf(input + at, sizeof input - at, "%s[", i ? "," : "");
      for (int j = 0; j < 10; j++) at += snprintf(input + at, sizeof input - at, "%s%d", j ? "," : "", cfg[i][j]);
      at += snprintf(input + at, sizeof input - at, "]");
    }
    snprintf(input + at, sizeof input - at, "]}");
    int skipped = 0;
    char* page = inpage_run("../../seabed/tools/inpage", "../ui/ui.html", "graph.js", input, NULL, &skipped);
    if (!page){
      if (skipped){ printf("  SKIP the graph check: no Chrome on this machine\n"); continue; }
      hz_checkf(0, "the graph ran in the page", "Steps %d", steps);
      continue;
    }
    int differ = 0, firstBad = -1; char eng[512], firstEng[512] = "", firstPage[512] = "";
    char* line = page;
    for (int i = 0; i < N_CFG; i++){
      char* nl = line ? strchr(line, '\n') : NULL;
      if (nl) *nl = 0;
      engineRow(argv[1], cfg[i], steps, eng, sizeof eng);
      if (!line || !sameInLoop(eng, line, steps)){
        if (firstBad < 0){ firstBad = i; snprintf(firstEng, sizeof firstEng, "%s", eng);
                           snprintf(firstPage, sizeof firstPage, "%s", line ? line : "(none)"); }
        differ++;
      }
      line = nl ? nl + 1 : NULL;
    }
    char what[96];
    snprintf(what, sizeof what, "Steps %d: the graph draws what the engine plays", steps);
    hz_checkf(differ == 0, what, "%d of %d settings differ", differ, N_CFG);
    if (differ){
      const int* c = cfg[firstBad];
      printf("       first: pattern %d hits %d mutes %d%% shift %d/%d/%d/%d oct %d spread %d%% amount %d%%\n"
             "       engine %s\n       graph  %s\n",
             c[0], c[1], c[2], c[3], c[6], c[7], c[8], c[4], c[5], c[9], firstEng, firstPage);
    }
    free(page);
  }
  hz_shutdown();
  return hz_report();
}
