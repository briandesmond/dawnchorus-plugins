/* The plugin loads, declares itself honestly, and every parameter it advertises
 * is one a host can actually use.
 *
 * A parameter whose default sits outside its own range, or whose stored index
 * has shifted, breaks every saved project silently -- so this checks the shape
 * of the parameter table, not just that there is one.
 */
#include "harness.h"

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
      /* Seed, Wave Octave, Wave Root and Appearance are hidden: off the
         interface, still saved. */
      if (strcmp(inf.name, "Seed") == 0 || strcmp(inf.name, "Wave Octave") == 0
          || strcmp(inf.name, "Wave Root") == 0
          || strcmp(inf.name, "Appearance") == 0) seedHidden++;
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
  hz_checkf(hidden == 4 && seedHidden == 4,
            "Seed, Wave Octave, Wave Root and Appearance, and only those, are hidden",
            "%d hidden", hidden);
  hz_check(seenReroll,       "Randoms is advertised", "");

  /* Note ports: this is a note effect, so it must take notes in and put them out. */
  const clap_plugin_note_ports_t* np =
    (const clap_plugin_note_ports_t*)hz_plugin->get_extension(hz_plugin, CLAP_EXT_NOTE_PORTS);
  hz_check(np != NULL, "the note-ports extension is present", "");
  if (np){
    hz_checkf(np->count(hz_plugin, true) >= 1, "it has a note input", "%u", np->count(hz_plugin, true));
    hz_checkf(np->count(hz_plugin, false) >= 1, "it has a note output", "%u", np->count(hz_plugin, false));
  }

  hz_shutdown();
  return hz_report();
}
