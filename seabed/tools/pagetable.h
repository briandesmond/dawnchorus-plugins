/* The page's parameter table is the plugin's (audit, 2026-12-18).
 *
 * Each ui-product.js keeps its own copy of the parameter table: range,
 * default, stepping. A copy that drifts from the plugin's is a knob that
 * draws one range and plays another, and nothing else notices: Shoal's page
 * checks only the COUNT at load (onHello), Swell's nothing at all. This reads
 * the table from the plugin, the way a host does, and asks the real ui.html
 * (headless Chrome, seabed/tools/inpage) to compare it with its own.
 *
 * The same run checks the names a screen reader hears: no control is named
 * "", "undefined", "null" or "NaN" (the Jump Direction tooltip read
 * "undefined"), and a control bound to a parameter is named for it: its name
 * is the host's name, or the end of it (Shoal's "Hits" knob is "Lane 3 Hits").
 *
 * A product's tools/pagetable.c includes its harness.h, then this, and calls
 * hz_pagetable(argv[1]).
 */
#ifndef SEABED_PAGETABLE_H
#define SEABED_PAGETABLE_H
#include <stdlib.h>
#include <string.h>
#include "inpage.h"

static size_t hz_json_str(char* out, size_t n, const char* s){
  size_t at = 0;
  if (at < n) out[at++] = '"';
  for (; *s && at + 3 < n; s++){
    if (*s == '"' || *s == '\\') out[at++] = '\\';
    out[at++] = *s;
  }
  if (at < n) out[at++] = '"';
  return at;
}

static int hz_pagetable(const char* path){
  hz_boot(path);
  const clap_plugin_params_t* pp =
      (const clap_plugin_params_t*)hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);
  hz_check(pp != NULL, "the plugin has a parameter table", "");
  if (!pp){ hz_shutdown(); return hz_report(); }
  const uint32_t n = pp->count(hz_plugin);
  const size_t cap = 256 + (size_t)n * 256;
  char* input = (char*)malloc(cap);
  size_t at = (size_t)snprintf(input, cap, "{\"params\":[");
  for (uint32_t i = 0; i < n; i++){
    clap_param_info_t info; memset(&info, 0, sizeof info);
    pp->get_info(hz_plugin, i, &info);
    at += (size_t)snprintf(input + at, cap - at, "%s{\"name\":", i ? "," : "");
    at += hz_json_str(input + at, cap - at, info.name);
    at += (size_t)snprintf(input + at, cap - at,
        ",\"min\":%.10g,\"max\":%.10g,\"def\":%.10g,\"stepped\":%d,\"hidden\":%d}",
        info.min_value, info.max_value, info.default_value,
        (info.flags & CLAP_PARAM_IS_STEPPED) ? 1 : 0,
        (info.flags & CLAP_PARAM_IS_HIDDEN) ? 1 : 0);
  }
  snprintf(input + at, cap - at, "]}");
  hz_shutdown();

  int skipped = 0;
  char* page = inpage_run("../../seabed/tools/inpage", "../ui/ui.html",
                          "../../seabed/tools/pagetable.js", input, NULL, &skipped);
  free(input);
  if (!page){
    if (skipped){ printf("  SKIP the page table check: no Chrome on this machine\n"); return hz_report(); }
    hz_check(0, "the page ran the table check", "");
    return hz_report();
  }
  /* The page answers one line per check: "ok|FAIL<TAB>what<TAB>detail". */
  for (char* line = page; line && *line; ){
    char* nl = strchr(line, '\n');
    if (nl) *nl = 0;
    char* what = strchr(line, '\t');
    char* detail = what ? strchr(what + 1, '\t') : NULL;
    if (what) *what++ = 0;
    if (detail) *detail++ = 0;
    if (what) hz_check(strcmp(line, "ok") == 0, what, detail ? detail : "");
    line = nl ? nl + 1 : NULL;
  }
  free(page);
  return hz_report();
}
#endif
