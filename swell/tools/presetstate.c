/* A preset, then a save, then a load -- the sequence a duplicated track makes.
 *
 * Reported: duplicating a track that was using a preset gave a copy playing the
 * defaults. If a preset's values do not reach the saved state, that is far
 * worse than a lost duplicate -- it means saving a project loses your preset.
 */
#include <string.h>
#include <math.h>
#include "harness.h"

static unsigned char blob[65536];
static uint32_t blobLen, blobRead;
static int64_t st_write(const clap_ostream_t* s, const void* buf, uint64_t n){
  (void)s; if (blobLen + n > sizeof blob) return -1;
  memcpy(blob + blobLen, buf, (size_t)n); blobLen += (uint32_t)n; return (int64_t)n;
}
static int64_t st_read(const clap_istream_t* s, void* buf, uint64_t n){
  (void)s; uint64_t left = blobLen - blobRead; if (n > left) n = left;
  memcpy(buf, blob + blobRead, (size_t)n); blobRead += (uint32_t)n; return (int64_t)n;
}

static const clap_plugin_params_t* PP;
static double getv(uint32_t id){ double v = 0; PP->get_value(hz_plugin, id, &v); return v; }
static void bind(void){
  PP = (const clap_plugin_params_t*)hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path); bind();

  const clap_plugin_preset_load_t* pl = (const clap_plugin_preset_load_t*)
    hz_plugin->get_extension(hz_plugin, CLAP_EXT_PRESET_LOAD);
  hz_checkf(pl != NULL, "preset-load is offered", "");
  if (!pl){ hz_shutdown(); return hz_report(); }

  /* Defaults first, so we can tell a preset from "nothing happened". */
  const uint32_t WATCH[] = { HZ_WAVE_STEPS, HZ_RATE, HZ_STEPS, HZ_NOTE_LENGTH,
                             HZ_SPREAD, HZ_MUTES, HZ_SWING, HZ_SEED };
  const int N = (int)(sizeof WATCH / sizeof WATCH[0]);
  double def[8];
  for (int i = 0; i < N; i++) def[i] = getv(WATCH[i]);

  /* Derived from the bundle we were handed, not hardcoded: the factory presets
     live inside the .clap now, so the path follows wherever it is installed.
     This check used to name /Library/Audio/Presets and broke the moment that
     folder stopped being where presets come from. */
  char file[2048];
  {
    char b[1600]; snprintf(b, sizeof b, "%s", path);
    for (int i = 0; i < 3; i++) {            /* MacOS/<bin> -> Contents -> .clap */
      char* slash = strrchr(b, '/');
      if (slash) *slash = 0;
    }
    snprintf(file, sizeof file, "%s/Contents/Resources/Presets/Rogue.swell", b);
  }
  const bool loaded = pl->from_location(hz_plugin,
      CLAP_PRESET_DISCOVERY_LOCATION_FILE, file, NULL);
  hz_checkf(loaded, "Rogue loads from its file", "%s", file);

  double after[8]; int moved = 0;
  for (int i = 0; i < N; i++){
    after[i] = getv(WATCH[i]);
    if (fabs(after[i] - def[i]) > 1e-9) moved++;
  }
  hz_checkf(moved > 0, "and it actually changes the sequence",
            "%d of %d watched parameters moved", moved, N);

  /* Save, exactly as a host does when duplicating. */
  const clap_plugin_state_t* st = (const clap_plugin_state_t*)
    hz_plugin->get_extension(hz_plugin, CLAP_EXT_STATE);
  blobLen = blobRead = 0;
  clap_ostream_t os = { NULL, st_write };
  const bool saved = st && st->save(hz_plugin, &os);
  hz_checkf(saved && blobLen > 0, "the state saves after a preset load",
            "%u bytes", blobLen);

  /* A FRESH instance, as the copy is, then load that state into it. */
  hz_shutdown();
  hz_boot(path); bind();
  blobRead = 0;
  clap_istream_t is = { NULL, st_read };
  const bool reloaded = st ? ((const clap_plugin_state_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_STATE))->load(hz_plugin, &is) : false;
  hz_checkf(reloaded, "and reloads into a fresh instance", "");

  int wrong = 0, backToDefault = 0;
  char detail[256] = {0};
  for (int i = 0; i < N; i++){
    const double got = getv(WATCH[i]);
    if (fabs(got - after[i]) > 1e-9){
      wrong++;
      if (fabs(got - def[i]) < 1e-9) backToDefault++;
      if (!detail[0])
        snprintf(detail, sizeof detail, "param %u: preset %.4f, reloaded %.4f",
                 WATCH[i], after[i], got);
    }
  }
  hz_checkf(wrong == 0, "the copy plays the preset, not the defaults",
            "%d wrong (%d of them back at the default)%s%s",
            wrong, backToDefault, detail[0] ? " -- " : "", detail);

  hz_shutdown();
  return hz_report();
}
