/* What a host shows, and what it does when you type into it.
 *
 * This is the one surface no other suite touches, and it has now shipped broken
 * twice. Once as "%d of %d" given a single argument, which printed 41883529 for
 * the second number. And once when Mutes stopped being a percentage and fell
 * through to the raw-float default, so a host's parameter list showed "0.53"
 * for a control whose own readout says "4 of 16".
 *
 * Neither is visible in Swell's own UI, which formats values in JavaScript --
 * that is exactly why they survived. Every check here goes through the CLAP
 * extension, the way a host does.
 */
#include <string.h>
#include <math.h>
#include "harness.h"

static const clap_plugin_params_t* PP;

static int infoFor(clap_id id, clap_param_info_t* out){
  for (uint32_t i = 0; i < PP->count(hz_plugin); i++){
    PP->get_info(hz_plugin, i, out);
    if (out->id == id) return 1;
  }
  return 0;
}

int main(int argc, char** argv){
  (void)argc;
  hz_boot(argv[1]);
  PP = (const clap_plugin_params_t*)
       hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);
  hz_check(PP != NULL, "the params extension is present", "");
  if (!PP){ hz_shutdown(); return hz_report(); }

  const uint32_t n = PP->count(hz_plugin);

  /* ---- 1. every value of every parameter formats ------------------------- */
  /* Swept across the whole declared range, because a formatting bug usually
     lives at one end of it. The buffer is poisoned first so an unterminated
     write is caught rather than read as whatever was there before. */
  {
    int bad = 0; char detail[160] = "";
    for (uint32_t i = 0; i < n; i++){
      clap_param_info_t inf; PP->get_info(hz_plugin, i, &inf);
      for (int s = 0; s <= 64; s++){
        const double v = inf.min_value + (inf.max_value - inf.min_value) * s / 64.0;
        char buf[128]; memset(buf, 0xAA, sizeof buf);
        int ok = PP->value_to_text(hz_plugin, inf.id, v, buf, sizeof buf);
        int terminated = 0;
        for (size_t k = 0; k < sizeof buf; k++) if (!buf[k]){ terminated = 1; break; }
        if (!ok || !terminated || !buf[0]){
          bad++;
          if (!detail[0]) snprintf(detail, sizeof detail, "%s at %.4f", inf.name, v);
          break;
        }
        /* A number far outside any range this plugin uses means a printf
           argument went missing -- the 41883529 bug, exactly. */
        long big = 0;
        /* Randomize's seed and press count are big on purpose (and hidden). */
        const int bigOk = inf.id == HZ_RAND_SEED || inf.id == HZ_RAND_COUNT;
        if (!bigOk && sscanf(buf, "%ld", &big) == 1 && (big > 1000 || big < -1000)){
          bad++;
          if (!detail[0]) snprintf(detail, sizeof detail, "%s printed \"%s\"", inf.name, buf);
          break;
        }
      }
    }
    hz_checkf(bad == 0, "every parameter formats across its whole range",
              "%u params, %d bad%s%s", n, bad, detail[0] ? ": " : "", detail);
  }

  /* ---- 2. no parameter shows a bare float -------------------------------- */
  /* The Mutes regression. Every control here means something -- a count, a
     percentage, a note value, a name -- so a readout that is only digits and a
     dot is a parameter that fell through to the default case. Anchor, Wave,
     Velocity, Seed and Sequence Length are plain numbers by design -- they
     name a slot or a MIDI value -- and Length is genuinely numeric. Octaves
     reads 0, 1, 2 by request (Brian, 2026-12-10), and Hits is a count, as in
     Shoal (2026-12-18). */
  {
    int bare = 0; char who[128] = "";
    for (uint32_t i = 0; i < n; i++){
      clap_param_info_t inf; PP->get_info(hz_plugin, i, &inf);
      if (inf.id == 0  || inf.id == 2  || inf.id == 4 || inf.id == 5 || inf.id == 7 ||
          inf.id == 9  || inf.id == 15 || inf.id == 16 || inf.id == 22 ||
          inf.id == HZ_RAND_SEED || inf.id == HZ_RAND_COUNT || inf.id == HZ_RAND_INCLUDE)
        continue;                                  /* numeric on purpose */
      char buf[128];
      const double mid = (inf.min_value + inf.max_value) * 0.5;
      if (!PP->value_to_text(hz_plugin, inf.id, mid, buf, sizeof buf)) continue;
      int onlyNumeric = 1;
      for (const char* c = buf; *c; c++)
        if (!((*c >= '0' && *c <= '9') || *c == '.' || *c == '-' || *c == '+')){
          onlyNumeric = 0; break;
        }
      if (onlyNumeric){
        bare++;
        if (!who[0]) snprintf(who, sizeof who, "%s shows \"%s\"", inf.name, buf);
      }
    }
    hz_checkf(bare == 0, "no parameter reads as a bare number in a host",
              "%d bare%s%s", bare, who[0] ? ": " : "", who);
  }

  /* ---- 3. what a host displays, a host can type back --------------------- */
  /* The round trip is the whole contract of text_to_value. It used to be
     strtod on whatever it was handed, so "50%" read as 50, clamped to the top
     of a 0..1 range, and became 100%. Same for "1/8" -> 1/1 and "16 of 32" ->
     32 of 32. Every one of those is a value the plugin itself had just
     printed. */
  {
    int broken = 0; char first[160] = "";
    for (uint32_t i = 0; i < n; i++){
      clap_param_info_t inf; PP->get_info(hz_plugin, i, &inf);
      for (int s = 0; s <= 16; s++){
        const double v = inf.min_value + (inf.max_value - inf.min_value) * s / 16.0;
        char shown[128], again[128];
        if (!PP->value_to_text(hz_plugin, inf.id, v, shown, sizeof shown)) continue;
        double back = 0.0;
        if (!PP->text_to_value(hz_plugin, inf.id, shown, &back)){
          broken++;
          if (!first[0]) snprintf(first, sizeof first, "%s rejects its own \"%s\"",
                                  inf.name, shown);
          break;
        }
        if (!PP->value_to_text(hz_plugin, inf.id, back, again, sizeof again)) continue;
        if (strcmp(shown, again) != 0){
          broken++;
          if (!first[0]) snprintf(first, sizeof first, "%s: \"%s\" typed back gives \"%s\"",
                                  inf.name, shown, again);
          break;
        }
      }
    }
    hz_checkf(broken == 0, "typing back what the plugin displays gives the same value",
              "%d parameter(s) fail the round trip%s%s",
              broken, first[0] ? " -- " : "", first);
  }

  /* ---- 4. the readouts a person actually types --------------------------- */
  /* Spot checks in the exact words a host puts in the box, because the sweep
     above only ever feeds back values the plugin chose. */
  {
    struct { clap_id id; const char* typed; const char* want; } t[] = {
      { 11, "50%",      "50%"      },   /* Humanize   */
      {  6, "25%",      "25%"      },   /* Length Random */
      { 13, "1/8",      "1/8"      },   /* Rate       */
      { 13, "1/16",     "1/16"     },
      {  4, "16",       "16"       },   /* Hits       */
      { 12, "40%",      "40%"      },   /* Mutes      */
      { 20, "Off",      "Off"      },   /* Rotate: 0, not the minimum */
      { 20, "Back",     "Back"     },
      {  0, "12",       "12"       },   /* Anchor is one-based on screen */
      {  9, "1",        "1"        },   /* Octaves    */
      { 10, "25%",      "25%"      },   /* Spread: full is 50% */
      { 16, "60%",      "60%"      },   /* Swing      */
      { 21, "2 loops",  "2 loops"  },   /* Cycle      */
      { 24, "Light",    "Light"    },   /* Appearance is a three-way now */
      { 24, "Dark",     "Dark"     },
      { 24, "System",   "System"   },
    };
    int wrong = 0; char first[160] = "";
    for (unsigned k = 0; k < sizeof t / sizeof t[0]; k++){
      clap_param_info_t inf;
      if (!infoFor(t[k].id, &inf)) continue;
      double v = 0.0; char got[128] = "(rejected)";
      if (PP->text_to_value(hz_plugin, t[k].id, t[k].typed, &v))
        PP->value_to_text(hz_plugin, t[k].id, v, got, sizeof got);
      if (strcmp(got, t[k].want) != 0){
        wrong++;
        if (!first[0]) snprintf(first, sizeof first, "%s: typed \"%s\", got \"%s\"",
                                inf.name, t[k].typed, got);
      }
    }
    hz_checkf(wrong == 0, "typed values land where a person would expect",
              "%d of 14 wrong%s%s", wrong, first[0] ? " -- " : "", first);
  }

  /* ---- 5. what the host is invited to automate --------------------------- */
  /* Appearance is a parameter -- it has to be saved with the project and come
     back with it -- but it is not automation material, and a host offering to
     record a colour scheme is offering a mistake.

     Everything else visible stays automatable and modulatable. The hidden
     ones are not offered: Seed, Randoms and the Randomize walk, and since
     2026-12-16 the settings-menu choices Retrigger, Sync to Song and MTS-ESP
     (see plugin.cpp). The check runs both ways so neither half can drift. */
  {
    int wrongOff = 0, wrongOn = 0; char first[96] = "";
    for (uint32_t i = 0; i < n; i++){
      clap_param_info_t inf; PP->get_info(hz_plugin, i, &inf);
      const int autom = (inf.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0;
      const int modul = (inf.flags & CLAP_PARAM_IS_MODULATABLE) != 0;
      if (inf.id == 24 || (inf.flags & CLAP_PARAM_IS_HIDDEN)){  /* Appearance, Seed */
        if (autom || modul) wrongOff++;
      } else if (!autom || !modul){
        wrongOn++;
        if (!first[0]) snprintf(first, sizeof first, "%s", inf.name);
      }
    }
    hz_checkf(wrongOff == 0, "Appearance and the hidden parameters are not offered for automation",
              "%d flag(s) still set", wrongOff);
    hz_checkf(wrongOn == 0, "every other parameter still is",
              "%d missing%s%s", wrongOn, first[0] ? ": " : "", first);
  }

  /* ---- 6. Rate is the seven rates the window offers ----------------------- */
  /* A stepped index, 0 = 1/1 .. 6 = 1/64, the same as Shoal's (2026-12-18).
     It was a continuous note value that snapped, so most of a host's lane was
     1/2 and 1/1. */
  {
    struct { double v; const char* want; } r[] = {
      { 0, "1/1" }, { 1, "1/2" }, { 2, "1/4" }, { 3, "1/8" }, { 4, "1/16" }, { 5, "1/32" }, { 6, "1/64" } };
    clap_param_info_t inf;
    hz_check(infoFor(HZ_RATE, &inf) && (inf.flags & CLAP_PARAM_IS_STEPPED) &&
             inf.min_value == 0 && inf.max_value == 6 && inf.default_value == 3,
             "Rate is stepped, 1/1 to 1/64, default 1/8", "");
    int wrong = 0; char first[96] = "";
    for (int k = 0; k < 7; k++){
      char txt[CLAP_NAME_SIZE] = "";
      PP->value_to_text(hz_plugin, HZ_RATE, r[k].v, txt, sizeof txt);
      if (strcmp(txt, r[k].want) != 0){
        wrong++;
        if (!first[0]) snprintf(first, sizeof first, "%.3f read \"%s\"", r[k].v, txt);
      }
    }
    hz_checkf(wrong == 0, "Rate reads as the nearest of the seven rates",
              "%d wrong%s%s", wrong, first[0] ? ": " : "", first);
  }

  hz_shutdown();
  return hz_report();
}
