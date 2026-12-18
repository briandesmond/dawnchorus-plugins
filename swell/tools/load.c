/* The plugin loads, declares itself honestly, and every parameter it advertises
 * is one a host can actually use.
 *
 * A parameter whose default sits outside its own range, or whose stored index
 * has shifted, breaks every saved project silently -- so this checks the shape
 * of the parameter table, not just that there is one.
 */
#include "harness.h"

/* State in and out, just enough to read the dice line. */
static char ld_buf[65536]; static uint64_t ld_len = 0, ld_pos = 0;
static int64_t ld_write(const clap_ostream_t* st, const void* b, uint64_t n){
  (void)st; if (ld_len + n > sizeof ld_buf - 1) return -1;
  memcpy(ld_buf + ld_len, b, n); ld_len += n; ld_buf[ld_len] = 0; return (int64_t)n;
}
static int64_t ld_read(const clap_istream_t* st, void* b, uint64_t n){
  (void)st; if (ld_pos >= ld_len) return 0;
  if (n > ld_len - ld_pos) n = ld_len - ld_pos;
  memcpy(b, ld_buf + ld_pos, n); ld_pos += n; return (int64_t)n;
}
static void ld_save(void){
  const clap_plugin_state_t* st = (const clap_plugin_state_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_STATE);
  clap_ostream_t os = { NULL, ld_write };
  if (st) st->save(hz_plugin, &os);
}
static void ld_load(void){
  const clap_plugin_state_t* st = (const clap_plugin_state_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_STATE);
  clap_istream_t is = { NULL, ld_read };
  ld_pos = 0;
  if (st) st->load(hz_plugin, &is);
}
static int ld_dice(void){
  const char* k = strstr(ld_buf, "\ninstance.dice ");
  return k ? atoi(k + 15) : -1;
}

int main(int argc, char** argv){
  (void)argc;
  hz_boot(argv[1]);

  const clap_plugin_params_t* pp =
    (const clap_plugin_params_t*)hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);
  hz_check(pp != NULL, "the params extension is present", "");
  if (!pp){ hz_shutdown(); return hz_report(); }

  uint32_t n = pp->count(hz_plugin);
  hz_checkf(n == HZ_PARAM_COUNT, "every parameter is declared",
            "%u declared, %d expected", n, HZ_PARAM_COUNT);

  int named = 0, ranged = 0, defaulted = 0, hidden = 0, readable = 0;
  int seenReroll = 0, seedHidden = 0;
  for (uint32_t i = 0; i < n && i < 64; i++){
    clap_param_info_t inf; memset(&inf, 0, sizeof inf);
    if (!pp->get_info(hz_plugin, i, &inf)) continue;
    if (inf.name[0] && inf.module[0]) named++;
    if (inf.min_value <= inf.max_value) ranged++;
    if (inf.default_value >= inf.min_value && inf.default_value <= inf.max_value) defaulted++;
    if (inf.flags & CLAP_PARAM_IS_HIDDEN){
      hidden++;
      /* Seed, Randoms, Wave Octave, Wave Root and Appearance are hidden: off
         the interface, still saved. */
      if (strcmp(inf.name, "Seed") == 0 || strcmp(inf.name, "Wave Octave") == 0
          || strcmp(inf.name, "Wave Root") == 0 || strcmp(inf.name, "Randoms") == 0
          || strcmp(inf.name, "Appearance") == 0
          /* Settings-menu choices, off hosts' lists since 2026-12-16. */
          || strcmp(inf.name, "Retrigger") == 0 || strcmp(inf.name, "Sync to Song") == 0
          || strcmp(inf.name, "MTS-ESP") == 0
          /* Blend: an experiment shelved 2026-12-18, kept in code. */
          || strcmp(inf.name, "Blend") == 0
          /* Randomize's walk: saved with the project, written by the page. */
          || strncmp(inf.name, "Randomize ", 10) == 0) seedHidden++;
    }
    double v = 0;
    if (pp->get_value(hz_plugin, inf.id, &v)) readable++;
    if (strcmp(inf.name, "Randoms") == 0) seenReroll = 1;
    /* A value the host cannot render is a value the user cannot read. */
    char txt[CLAP_NAME_SIZE];
    if (!pp->value_to_text(hz_plugin, inf.id, inf.default_value, txt, sizeof txt))
      txt[0] = 0;
    if (!txt[0]) hz_checkf(0, "parameter renders its value", "index %u has no text", i);
  }
  hz_checkf(named == (int)n,      "every parameter has a name and a module", "%d of %u", named, n);
  hz_checkf(ranged == (int)n,     "no parameter has an inverted range", "%d of %u", ranged, n);
  hz_checkf(defaulted == (int)n,  "every default sits inside its own range", "%d of %u", defaulted, n);
  hz_checkf(readable == (int)n,   "every parameter reads back by id", "%d of %u", readable, n);
  hz_checkf(hidden == 12 && seedHidden == 12,
            "Seed, Randoms, Octave, Root, Appearance, Randomize's 3, Retrigger, Sync, MTS-ESP, Blend (only) hidden",
            "%d hidden", hidden);
  hz_check(seenReroll,       "Randoms is still declared, so a saved Evolve loads", "");

  /* Note ports: this is a note effect, so it must take notes in and put them out. */
  const clap_plugin_note_ports_t* np =
    (const clap_plugin_note_ports_t*)hz_plugin->get_extension(hz_plugin, CLAP_EXT_NOTE_PORTS);
  hz_check(np != NULL, "the note-ports extension is present", "");
  if (np){
    hz_checkf(np->count(hz_plugin, true) >= 1, "it has a note input", "%u", np->count(hz_plugin, true));
    hz_checkf(np->count(hz_plugin, false) >= 1, "it has a note output", "%u", np->count(hz_plugin, false));
  }

  hz_shutdown();

  /* Each new Swell throws its own dice (Brian, 2026-12-10), so two on two
     tracks vary differently. The dice are NOT the Seed parameter: every
     parameter must start at its default and two fresh instances must agree
     (clap-validator checks both). They ride in the state as "instance.dice".
     The harnesses pin them with SWELL_TEST_SEED; without it, twenty fresh
     instances must not all throw the same, Seed must read its default in
     every one, and the dice must survive a save and reload. */
  {
    const char* pinned = getenv("SWELL_TEST_SEED");
    char keep[16] = ""; if (pinned) snprintf(keep, sizeof keep, "%s", pinned);
    unsetenv("SWELL_TEST_SEED");
    int seen[8] = {0}, distinct = 0, notDefault = 0, lost = 0;
    for (int i = 0; i < 20; i++){
      hz_boot(argv[1]);
      const clap_plugin_params_t* p2 = (const clap_plugin_params_t*)
          hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);
      double v = -1; if (p2) p2->get_value(hz_plugin, HZ_SEED, &v);
      if (v != 0.0) notDefault++;
      ld_len = 0; ld_save();
      const int d = ld_dice();
      if (d >= 0 && d < 8 && !seen[d]++) distinct++;
      hz_shutdown();
      /* A fresh instance loading that state plays the same dice. */
      hz_boot(argv[1]);
      ld_load();
      ld_len = 0; ld_save();
      if (ld_dice() != d) lost++;
      hz_shutdown();
    }
    if (keep[0]) setenv("SWELL_TEST_SEED", keep, 1);
    hz_checkf(notDefault == 0, "Seed starts at its default in every new Swell",
              "%d of 20 did not", notDefault);
    hz_checkf(distinct >= 2, "a new Swell throws its own dice",
              "%d different dice in 20 new instances", distinct);
    hz_checkf(lost == 0, "the dice survive a save and reload", "%d of 20 changed", lost);
  }
  return hz_report();
}
