/* Seabed: what a CLAP plugin declares, and what the format expects of it.
 *
 * Two kinds of check. The first is conformance -- things the spec requires or
 * that a host will misbehave without: a complete descriptor, both spellings of
 * every extension that has a draft id, parameters that round-trip their own
 * text, note ports that declare their dialects.
 *
 * The second is a RECOMMENDATION list. A plugin is not wrong for declining an
 * extension; Swell declines transport-control and note-name for reasons it
 * writes down. What is wrong is declining one by accident, so those are
 * reported rather than failed, and the report is the point.
 */
/* NOT a translation unit on its own: a product includes its own tools/harness.h
   (which sets HZ_PLUGIN_ID and HZ_HOST_NAME) and then this. A quoted include
   resolves next to the INCLUDING file first, so a shared .c that says
   #include "harness.h" would always find seabed's rather than the product's. */
#include <string.h>
#include <stdio.h>

static const clap_plugin_t* P;

static const void* ext(const char* id) { return P->get_extension(P, id); }

/* An extension with a draft id has to answer BOTH spellings: hosts still ask
 * by the old one, and answering only the new one makes the plugin look like it
 * has no support at all. Swell shipped for weeks that way. */
static void both_spellings(const char* a, const char* b, const char* what) {
  const void* x = ext(a);
  const void* y = ext(b);
  if (!x && !y) return;                    /* not offered; that is a choice */
  hz_checkf(x && y, what, (x && y) ? "both" : (x ? "STABLE ONLY" : "COMPAT ONLY"));
}

int main(int argc, char** argv) {
  setvbuf(stdout, NULL, _IONBF, 0);   /* so a crash cannot swallow the trail */
  if (argc < 2) { printf("usage: clap_audit <binary>\n"); return 2; }
  /* create + init only. The audit inspects what the plugin DECLARES; it never
     processes audio, so activating and wiring a transport is setup this does
     not need and cannot be blamed for. */
  P = hz_create(argv[1]);
  if (!P->init(P)) { printf("init failed\n"); return 2; }

  printf("\n  DESCRIPTOR\n");
  const clap_plugin_descriptor_t* d =
      hz_factory->get_plugin_descriptor(hz_factory, 0);
  hz_checkf(d->id && *d->id, "has an id", "%s", d->id ? d->id : "");
  hz_checkf(d->name && *d->name, "has a name", "%s", d->name ? d->name : "");
  hz_check(d->vendor && *d->vendor, "has a vendor", "");
  hz_check(d->version && *d->version, "has a version", "");
  int nfeat = 0; for (const char* const* f = d->features; f && *f; f++) nfeat++;
  hz_checkf(nfeat > 0, "declares at least one feature", "%d", nfeat);
  /* A host sorts by these, and an empty string is not the same as absent --
   * some hosts render it as a blank menu entry. */
  hz_check(!d->url || *d->url, "url is absent or real, never an empty string", "");
  hz_check(!d->manual_url || *d->manual_url, "manual url likewise", "");
  hz_check(!d->support_url || *d->support_url, "support url likewise", "");

  printf("\n  REQUIRED EXTENSIONS\n");
  hz_check(ext(CLAP_EXT_PARAMS) != NULL,      "params", "");
  hz_check(ext(CLAP_EXT_STATE) != NULL,       "state", "");
  hz_check(ext(CLAP_EXT_GUI) != NULL,         "gui", "");
  hz_check(ext(CLAP_EXT_NOTE_PORTS) != NULL,  "note-ports", "");
  hz_check(ext(CLAP_EXT_AUDIO_PORTS) != NULL, "audio-ports", "");

  printf("\n  DRAFT/STABLE ID PAIRS\n");
  both_spellings(CLAP_EXT_PARAM_INDICATION, CLAP_EXT_PARAM_INDICATION_COMPAT,
                 "param-indication answers both ids");
  both_spellings(CLAP_EXT_REMOTE_CONTROLS, CLAP_EXT_REMOTE_CONTROLS_COMPAT,
                 "remote-controls answers both ids");
  both_spellings(CLAP_EXT_CONTEXT_MENU, CLAP_EXT_CONTEXT_MENU_COMPAT,
                 "context-menu answers both ids");
  both_spellings(CLAP_EXT_PRESET_LOAD, CLAP_EXT_PRESET_LOAD_COMPAT,
                 "preset-load answers both ids");

  printf("\n  PARAMETERS\n");
  const clap_plugin_params_t* pr = ext(CLAP_EXT_PARAMS);
  uint32_t n = pr ? pr->count(P) : 0;
  hz_checkf(n > 0, "declares parameters", "%u", n);
  int unnamed = 0, nomodule = 0, badrange = 0, notext = 0, noround = 0, automatable = 0;
  for (uint32_t i = 0; i < n; i++) {
    clap_param_info_t info;
    if (!pr->get_info(P, i, &info)) { badrange++; continue; }
    if (!info.name[0]) unnamed++;
    if (!info.module[0]) nomodule++;
    if (!(info.min_value <= info.default_value && info.default_value <= info.max_value))
      badrange++;
    if (info.flags & CLAP_PARAM_IS_AUTOMATABLE) automatable++;
    char txt[128];
    if (!pr->value_to_text(P, info.id, info.default_value, txt, sizeof txt)) { notext++; continue; }
    /* A host lets you TYPE into a parameter. If the text it just showed you
     * does not read back, typing what is already there changes the value. */
    double back;
    if (pr->text_to_value && !pr->text_to_value(P, info.id, txt, &back)) noround++;
  }
  hz_checkf(unnamed == 0, "every parameter has a name", "%d without", unnamed);
  hz_checkf(nomodule == 0, "every parameter has a module", "%d without", nomodule);
  hz_checkf(badrange == 0, "min <= default <= max everywhere", "%d bad", badrange);
  hz_checkf(notext == 0, "every parameter renders its value as text", "%d fail", notext);
  /* Reported, not failed. A view setting -- Appearance, a picker layout -- is
     legitimately not automatable, and a host showing it in an automation lane
     is worse than not. What matters is that the number is small and known. */
  printf("  --   %-52s %d of %u\n", "parameters marked automatable", automatable, n);
  hz_checkf(noround <= 0, "and the text it shows reads back",
            "%d do not round-trip", noround);

  /* A list of named choices is an enum, so a host can show it as a menu
     (audit, 2026-12-18: none were marked). An enum is stepped and names every
     choice differently; a short stepped parameter whose every value is a word
     ("Off"/"On", "Straight"/"Triplet") is an enum. */
  int badenum = 0, unmarked = 0; char badname[64] = "", unmarkedname[64] = "";
  for (uint32_t i = 0; i < n; i++) {
    clap_param_info_t info;
    if (!pr->get_info(P, i, &info) || (info.flags & CLAP_PARAM_IS_HIDDEN)) continue;
    const int stepped = (info.flags & CLAP_PARAM_IS_STEPPED) != 0;
    const int isEnum  = (info.flags & CLAP_PARAM_IS_ENUM) != 0;
    const double span = info.max_value - info.min_value;
    if (!stepped) { if (isEnum) { badenum++; snprintf(badname, sizeof badname, "%s", info.name); } continue; }
    if (span > 127) continue;
    char seen[128][64]; int k = 0, dup = 0, words = 1;
    for (double v = info.min_value; v <= info.max_value + 1e-9 && k < 128; v += 1.0, k++) {
      if (!pr->value_to_text(P, info.id, v, seen[k], sizeof seen[k])) seen[k][0] = 0;
      for (int j = 0; j < k; j++) if (!strcmp(seen[j], seen[k])) dup = 1;
      char* end = NULL; strtod(seen[k], &end);
      if (!seen[k][0] || (end && end != seen[k] && *end == 0)) words = 0;   /* a bare number */
    }
    if (isEnum && dup) { badenum++; snprintf(badname, sizeof badname, "%s", info.name); }
    if (!isEnum && words && span <= 11) { unmarked++; snprintf(unmarkedname, sizeof unmarkedname, "%s", info.name); }
  }
  hz_checkf(badenum == 0, "every enum is stepped and names each choice once",
            "%d bad%s%s", badenum, badenum ? ", e.g. " : "", badname);
  hz_checkf(unmarked == 0, "every list of named choices is marked an enum",
            "%d unmarked%s%s", unmarked, unmarked ? ", e.g. " : "", unmarkedname);

  printf("\n  NOTE PORTS\n");
  const clap_plugin_note_ports_t* np = ext(CLAP_EXT_NOTE_PORTS);
  uint32_t nin = np ? np->count(P, true) : 0, nout = np ? np->count(P, false) : 0;
  /* A note generator with no INPUT is unplaceable in Bitwig: not a note effect,
   * which must sit in a chain, and not an instrument, which must make audio.
   * It indexes the file with no metadata and lists nothing. */
  hz_checkf(nin >= 1, "declares a note input", "%u", nin);
  hz_checkf(nout >= 1, "declares a note output", "%u", nout);
  int dialects_ok = 1;
  for (uint32_t d2 = 0; d2 < nout; d2++) {
    clap_note_port_info_t pi;
    if (!np->get(P, d2, false, &pi) || !pi.supported_dialects) dialects_ok = 0;
  }
  hz_check(dialects_ok, "every output port declares its dialects", "");

  printf("\n  STATE\n");
  const clap_plugin_state_t* st = ext(CLAP_EXT_STATE);
  hz_check(st && st->save && st->load, "state can be saved and loaded", "");

  printf("\n  GUI\n");
  const clap_plugin_gui_t* g = ext(CLAP_EXT_GUI);
  if (g) {
    uint32_t w = 0, h = 0;
    hz_check(g->get_size && g->get_size(P, &w, &h) && w && h, "reports a size", "");
    hz_check(g->can_resize && g->can_resize(P), "says whether it resizes", "");
    clap_gui_resize_hints_t hints;
    int gh = g->get_resize_hints && g->get_resize_hints(P, &hints);
    hz_check(gh, "offers resize hints", "");
    if (gh && hints.preserve_aspect_ratio)
      hz_checkf(hints.aspect_ratio_width && hints.aspect_ratio_height,
                "and a real aspect ratio with them",
                "%u:%u", hints.aspect_ratio_width, hints.aspect_ratio_height);
  }

  printf("\n  RECOMMENDED (declining is a choice; declining by accident is not)\n");
  struct { const char* id; const char* why; } rec[] = {
    { CLAP_EXT_PARAM_INDICATION, "show what the host is automating" },
    { CLAP_EXT_REMOTE_CONTROLS,  "pages of eight for hardware" },
    { CLAP_EXT_STATE_CONTEXT,    "duplicate vs preset vs project" },
    { CLAP_EXT_CONTEXT_MENU,     "right-click reaches the host's menu" },
    { CLAP_EXT_VOICE_INFO,       "what the host may modulate per voice" },
    { CLAP_EXT_NOTE_NAME,        "name fixed-pitch notes in the editor" },
    { CLAP_EXT_LATENCY,          "report latency, even if zero" },
    { CLAP_EXT_RENDER,           "know an offline bounce from live" },
  };
  for (size_t i = 0; i < sizeof rec / sizeof rec[0]; i++)
    printf("  %-4s %-52s %s\n", ext(rec[i].id) ? "yes" : "--", rec[i].id, rec[i].why);

  return hz_report();
}
