/* Appearance is the person's, not the project's.
 *
 * A project saved while the default was System carries appearance 0, and
 * loading it used to repaint the window light on a light Mac. Now every
 * instance starts from the user's own choice and no state or preset moves it.
 * SHOAL_PREFS_DIR points the preference file at a scratch folder, so this
 * never touches the real one. */
#include "harness.h"
#include <clap/ext/state.h>
#include <clap/ext/state-context.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char* rd_buf; static size_t rd_len, rd_pos;
static int64_t rd(const clap_istream_t* s, void* b, uint64_t n){
  (void)s; size_t k = rd_len - rd_pos; if (k > n) k = (size_t)n;
  memcpy(b, rd_buf + rd_pos, k); rd_pos += k; return (int64_t)k;
}
static double get(uint32_t id){
  const clap_plugin_params_t* p = hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);
  double v = -1; p->get_value(hz_plugin, id, &v); return v;
}

int main(int argc, char** argv){
  const char* path = argc > 1 ? argv[1] : "shoal-clap.clap";
  char dir[] = "/tmp/shoal-prefs-XXXXXX";
  if (!mkdtemp(dir)) return 2;
  setenv("SHOAL_PREFS_DIR", dir, 1);

  /* No choice made yet: the default, Dark. */
  hz_boot(path);
  hz_checkf(get(HZ_G_APPEARANCE) == 2, "no choice yet opens Dark", "%g", get(HZ_G_APPEARANCE));
  hz_shutdown();

  /* The user chose Light in some earlier window. */
  char f[256]; snprintf(f, sizeof f, "%s/appearance", dir);
  FILE* fp = fopen(f, "w"); fputs("1\n", fp); fclose(fp);
  hz_boot(path);
  hz_checkf(get(HZ_G_APPEARANCE) == 1, "a new instance opens in your choice", "%g", get(HZ_G_APPEARANCE));

  /* Read-only to the host: no saved state carries it, so a host that could
     set it would see its change vanish on reload. */
  { const clap_plugin_params_t* pp = hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);
    int ro = 0;
    for (uint32_t i = 0; pp && i < pp->count(hz_plugin); i++) {
      clap_param_info_t in;
      if (pp->get_info(hz_plugin, i, &in) && in.id == HZ_G_APPEARANCE)
        ro = (in.flags & CLAP_PARAM_IS_READONLY) && !(in.flags & CLAP_PARAM_IS_AUTOMATABLE);
    }
    hz_check(ro, "the host cannot set it", ""); }

  /* An old project: appearance System, Length 16. */
  const char* st = "Shoal State 1\nglobal.appearance 0\nglobal.length 16\n";
  clap_istream_t is = { NULL, rd };
  const clap_plugin_state_t* s = hz_plugin->get_extension(hz_plugin, CLAP_EXT_STATE);
  rd_buf = st; rd_len = strlen(st); rd_pos = 0;
  hz_check(s && s->load(hz_plugin, &is), "old project loads", "");
  hz_checkf(get(HZ_G_APPEARANCE) == 1, "and keeps your appearance", "%g", get(HZ_G_APPEARANCE));
  hz_checkf(get(HZ_G_LENGTH) == 16, "and takes everything else", "length %g", get(HZ_G_LENGTH));

  const clap_plugin_state_context_t* sc = hz_plugin->get_extension(hz_plugin, CLAP_EXT_STATE_CONTEXT);
  if (sc) {
    rd_buf = "Shoal State 1\nglobal.appearance 2\n"; rd_len = strlen(rd_buf); rd_pos = 0;
    sc->load(hz_plugin, &is, CLAP_STATE_CONTEXT_FOR_PROJECT);
    hz_checkf(get(HZ_G_APPEARANCE) == 1, "a project context load keeps it too", "%g", get(HZ_G_APPEARANCE));
    rd_buf = "Shoal State 1\nglobal.appearance 0\n"; rd_len = strlen(rd_buf); rd_pos = 0;
    sc->load(hz_plugin, &is, CLAP_STATE_CONTEXT_FOR_PRESET);
    hz_checkf(get(HZ_G_APPEARANCE) == 1, "so does a preset", "%g", get(HZ_G_APPEARANCE));
  }
  hz_shutdown();
  unlink(f); rmdir(dir);
  return hz_report();
}
