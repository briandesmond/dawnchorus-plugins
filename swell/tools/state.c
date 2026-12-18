/* Saving and reloading a project.
 *
 * The failure this guards is quiet and expensive: a parameter index that moves
 * makes every previously saved project read the wrong value out of every
 * control after it, and stateLoad returning false reads to a host as the plugin
 * being broken rather than the project being old.
 */
#include <math.h>
#include "harness.h"

/* A growable byte buffer standing in for the host's project file. */
static unsigned char blob[65536];
static uint32_t blobLen, blobRead;

static int64_t st_write(const clap_ostream_t* s, const void* buf, uint64_t n){
  (void)s;
  if (blobLen + n > sizeof blob) return -1;
  memcpy(blob + blobLen, buf, (size_t)n);
  blobLen += (uint32_t)n;
  return (int64_t)n;
}
static int64_t st_read(const clap_istream_t* s, void* buf, uint64_t n){
  (void)s;
  uint64_t left = blobLen - blobRead;
  if (n > left) n = left;
  memcpy(buf, blob + blobRead, (size_t)n);
  blobRead += (uint32_t)n;
  return (int64_t)n;
}

static const clap_plugin_params_t* params(void){
  return (const clap_plugin_params_t*)hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);
}
static const clap_plugin_state_t* state(void){
  return (const clap_plugin_state_t*)hz_plugin->get_extension(hz_plugin, CLAP_EXT_STATE);
}
static double getp(uint32_t id){
  double v = 0; params()->get_value(hz_plugin, id, &v); return v;
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);

  hz_check(state() != NULL, "the state extension is present", "");
  if (!state()){ hz_shutdown(); return hz_report(); }

  /* A patch that touches every kind of parameter: stepped, continuous, a
     switch, and the one most recently appended. */
  const uint32_t ids[]  = { HZ_ANCHOR_PATTERN, HZ_SHAPE, HZ_WAVE_STEPS, HZ_NOTE_LENGTH,
                            HZ_VELOCITY, HZ_OCTAVES, HZ_SPREAD, HZ_HUMANIZE,
                            HZ_MUTES, HZ_RATE, HZ_DIVISION, HZ_STEPS, HZ_SWING,
                            HZ_MOTION_ROTATE, HZ_CYCLE, HZ_SEED, HZ_REROLL_PER_LOOP,
                            HZ_ANCHOR_ON, HZ_WAVES_ON, HZ_APPEARANCE,
                            HZ_WAVE_OCTAVE, HZ_WAVE_ROOT };
  const double   vals[] = { 37, 21, 0.6875, 2.5,
                            12, 2, 0.75, 0.4,
                            0.3, 0.0625, 1, 24, 0.66,
                            -1, 1, 19, 1,
                            0, 1, 1,
                            1, 1 };
  const int N = (int)(sizeof ids / sizeof ids[0]);

  for (int i = 0; i < N; i++) hz_param(ids[i], vals[i]);
  hz_block();

  /* What the plugin says it holds, before saving. */
  double before[64];
  for (int i = 0; i < N; i++) before[i] = getp(ids[i]);

  blobLen = 0;
  clap_ostream_t os = { NULL, st_write };
  hz_check(state()->save(hz_plugin, &os), "the sequence saves", "");
  hz_checkf(blobLen > 0, "the saved state has content", "%u bytes", blobLen);

  /* ---- reload into a brand new instance --------------------------------- */
  hz_shutdown();
  hz_boot(path);
  blobRead = 0;
  clap_istream_t is = { NULL, st_read };
  hz_check(state()->load(hz_plugin, &is), "a saved state loads", "");

  {
    int wrong = 0, firstWrong = -1;
    for (int i = 0; i < N; i++){
      double now = getp(ids[i]);
      if (fabs(now - before[i]) > 1e-6){
        wrong++;
        if (firstWrong < 0) firstWrong = i;
      }
    }
    hz_checkf(wrong == 0, "every parameter comes back exactly as saved",
              wrong ? "%d wrong, first is id %u (%.4f became %.4f)" : "all %d identical",
              wrong ? wrong : N,
              wrong ? ids[firstWrong] : 0,
              wrong ? before[firstWrong] : 0.0,
              wrong ? getp(ids[firstWrong]) : 0.0);
  }

  /* ---- the reloaded patch actually plays the same ------------------------ */
  /* Values matching is necessary but not sufficient: the engine has to have
     been told about them too. */
  {
    static signed char a[40], b[40];
    double sps = hz_sps(0.0625);
    /* Both runs from the same point on the timeline -- the second one boots
       fresh, so this one has to be wound back to match it. */
    hz_rewind();
    hz_clear_events();
    hz_note_on(60);
    hz_run_steps(16, 0.0625);
    memset(b, -1, sizeof b);
    for (int i = 0; i < hz_nev; i++){
      if (!hz_ev[i].on) continue;
      long s = (long)(hz_ev[i].at / sps);
      if (s >= 0 && s < 40 && b[s] < 0) b[s] = (signed char)hz_ev[i].key;
    }

    /* Same patch, set by hand rather than loaded. */
    hz_shutdown(); hz_boot(path);
    for (int i = 0; i < N; i++) hz_param(ids[i], vals[i]);
    hz_block();
    hz_rewind();          /* the block above moved the transport; match run one */
    hz_clear_events();
    hz_note_on(60);
    hz_run_steps(16, 0.0625);
    memset(a, -1, sizeof a);
    for (int i = 0; i < hz_nev; i++){
      if (!hz_ev[i].on) continue;
      long s = (long)(hz_ev[i].at / sps);
      if (s >= 0 && s < 40 && a[s] < 0) a[s] = (signed char)hz_ev[i].key;
    }
    hz_check(memcmp(a, b, 40) == 0, "a reloaded sequence plays what it played before", "");
  }

  /* ---- an unreadable state falls back to defaults, and SUCCEEDS -----------
     There is only one format now, so any older project holds a blob this build
     cannot read. It must NOT report failure: a DAW treats a false return from
     load() as the plugin being broken and refuses to instantiate it, which is
     precisely what happened in Bitwig -- every existing project stopped
     loading the moment the magic changed. Losing an old project's settings is
     the accepted cost of dropping compatibility; looking broken is not. */
  {
    const uint32_t SQL1 = 0x53514C31, SQL2 = 0x53514C32, SQL3 = 0x53514C33;
    const uint32_t old[3] = { SQL1, SQL2, SQL3 };
    const char* names[3] = { "SQL1", "SQL2", "SQL3" };
    for (int k = 0; k < 3; k++){
      hz_shutdown(); hz_boot(path);
      hz_param(HZ_STEPS, 29); hz_block();          /* something non-default */
      memcpy(blob, &old[k], 4);
      uint32_t c = 26; memcpy(blob + 4, &c, 4); blobLen = 8;
      for (uint32_t i = 0; i < c; i++){ double v = 0.5; memcpy(blob+blobLen,&v,8); blobLen += 8; }
      blobRead = 0;
      clap_istream_t is = { NULL, st_read };
      char label[80];
      snprintf(label, sizeof label, "a %s project loads rather than reporting failure", names[k]);
      hz_check(state()->load(hz_plugin, &is), label, "");
      snprintf(label, sizeof label, "  and comes back at defaults, not misread");
      hz_checkf(fabs(getp(HZ_STEPS) - 16.0) < 1e-6, label, "Steps = %.0f", getp(HZ_STEPS));
    }
  }

  /* ---- an SQL4 project keeps its settings ---------------------------------
     SQL4 was the last binary format: values by parameter INDEX. It is read
     through a frozen id table, so these projects open as they were saved
     however the parameters are reordered from now on. The harness's HZ_ ids
     are those same indices. */
  {
    hz_shutdown(); hz_boot(path);
    const uint32_t SQL4 = 0x53514C34, c = 25;
    double legacy[25];
    for (uint32_t i = 0; i < c; i++) legacy[i] = -1e9;  /* below every minimum */
    /* SQL4 predates Wave Octave and Wave Root, so only the older ids go in. */
    for (int i = 0; i < N; i++) if (ids[i] < c) legacy[ids[i]] = before[i];
    for (uint32_t i = 0; i < c; i++)
      if (legacy[i] == -1e9) legacy[i] = getp(i);        /* untouched: default */
    /* SQL4 wrote the old units (state version 2: Rate a note value, Hits a
       share, percents 0..1), and Swing as "global.shuffle", 0.5..0.75. Both
       are converted on load, so write them the way SQL4 did. */
    for (uint32_t i = 0; i < c; i++) legacy[i] = hz_swell_old_units(i, legacy[i]);
    legacy[HZ_SWING] = 0.5 + legacy[HZ_SWING] / 2.0;
    memcpy(blob, &SQL4, 4); memcpy(blob + 4, &c, 4); blobLen = 8;
    memcpy(blob + 8, legacy, sizeof legacy); blobLen += sizeof legacy;
    blobRead = 0;
    clap_istream_t is = { NULL, st_read };
    hz_check(state()->load(hz_plugin, &is), "an SQL4 project loads", "");
    hz_block();
    int wrong = 0, firstWrong = -1;
    for (int i = 0; i < N; i++)
      if (ids[i] < c && fabs(getp(ids[i]) - before[i]) > 1e-6){ wrong++; if (firstWrong < 0) firstWrong = i; }
    hz_checkf(wrong == 0, "  and every value comes back as it was saved",
              wrong ? "%d wrong, first is id %u" : "all %d identical",
              wrong ? wrong : N, wrong ? ids[firstWrong] : 0);
  }

  /* ---- the text format is read by NAME ----------------------------------- */
  /* Order does not matter, unknown ids are skipped, and anything unmentioned
     is a default: the whole reason the format changed. */
  {
    hz_shutdown(); hz_boot(path);
    hz_param(HZ_STEPS, 29);                           /* must not survive */
    hz_param(HZ_WAVE_OCTAVE, 1); hz_param(HZ_WAVE_ROOT, 1); hz_block();
    const char* text = "Swell State 2\n"
                       "global.seed 5\n"
                       "no.such.parameter 3\n"
                       "note.velocity 64\n";
    blobLen = (uint32_t)strlen(text); memcpy(blob, text, blobLen);
    blobRead = 0;
    clap_istream_t is = { NULL, st_read };
    hz_check(state()->load(hz_plugin, &is), "a hand-written state loads", "");
    hz_block();
    hz_checkf(fabs(getp(HZ_SEED) - 5) < 1e-6 && fabs(getp(HZ_VELOCITY) - 64) < 1e-6,
              "  values are matched by name, in any order",
              "Seed %.0f, Velocity %.0f", getp(HZ_SEED), getp(HZ_VELOCITY));
    hz_checkf(fabs(getp(HZ_STEPS) - 16) < 1e-6,
              "  and what it does not mention is a default",
              "Steps = %.0f", getp(HZ_STEPS));
    /* A state with neither line gets the product's voicing: Waves in the
       octave held, root left out. */
    hz_checkf(getp(HZ_WAVE_OCTAVE) < 0.5 && getp(HZ_WAVE_ROOT) < 0.5,
              "  a state without them plays the Waves in the octave held, no root",
              "Wave Octave %.0f, Wave Root %.0f", getp(HZ_WAVE_OCTAVE), getp(HZ_WAVE_ROOT));
  }

  /* ---- a current save is not migrated twice ------------------------------ */
  /* A freshly written save has to come back untouched. Applying it again would add 100 every time a project
     was opened and re-saved. */
  {
    hz_shutdown(); hz_boot(path);
    hz_param(HZ_VELOCITY, 72); hz_block();
    blobLen = 0;
    clap_ostream_t os3 = { NULL, st_write };
    state()->save(hz_plugin, &os3);
    hz_shutdown(); hz_boot(path);
    blobRead = 0;
    clap_istream_t is4 = { NULL, st_read };
    state()->load(hz_plugin, &is4);
    hz_checkf(fabs(getp(HZ_VELOCITY) - 72.0) < 1e-6,
              "a current save is not migrated a second time",
              "72 came back as %.0f", getp(HZ_VELOCITY));
  }

  /* ---- garbage is refused, not crashed on ------------------------------- */
  {
    hz_shutdown(); hz_boot(path);
    blobLen = 64;
    for (uint32_t i = 0; i < blobLen; i++) blob[i] = (unsigned char)(i * 37 + 11);
    blobRead = 0;
    clap_istream_t is3 = { NULL, st_read };
    state()->load(hz_plugin, &is3);       /* must not crash; verdict is reaching here */
    hz_check(1, "loading nonsense does not crash the plugin", "");
    /* And it must still play afterwards. */
    hz_clear_events();
    hz_note_on(60);
    hz_run_steps(8, 0.125);
    hz_checkf(hz_count(1) > 0, "the plugin still plays after a bad load",
              "%d notes", hz_count(1));
  }

  hz_shutdown();
  return hz_report();
}
