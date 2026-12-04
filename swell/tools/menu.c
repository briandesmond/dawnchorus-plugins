/* The context menu, from the host's side.
 *
 * The plugin contributes no items of its own -- the host already offers Reset,
 * and a second copy of it is clutter that disagrees the day a default changes.
 * What the extension is FOR here is the other direction: it is the plugin half
 * of the handshake that lets a right-click on a knob ask the host to show its
 * own parameter menu, which is where assigning a modulator lives.
 *
 * So what is worth pinning down is that the extension is present and answers
 * safely -- including for targets it knows nothing about, since a host is free
 * to ask about a global menu or a parameter that does not exist.
 */
#include <string.h>
#include "harness.h"

/* A builder that records rather than draws. */
static int g_items;
static bool add_item(const struct clap_context_menu_builder* b, uint32_t kind,
                     const void* data){ (void)b;(void)kind;(void)data; g_items++; return true; }
static bool supports(const struct clap_context_menu_builder* b, uint32_t kind){
  (void)b;(void)kind; return true; }

int main(int argc, char** argv){
  (void)argc;
  hz_boot(argv[1]);

  const clap_plugin_context_menu_t* cm =
    (const clap_plugin_context_menu_t*)hz_plugin->get_extension(hz_plugin,
                                                CLAP_EXT_CONTEXT_MENU);
  hz_check(cm != NULL, "the context-menu extension is present", "");
  if (!cm){ hz_shutdown(); return hz_report(); }

  clap_context_menu_builder_t builder;
  memset(&builder, 0, sizeof builder);
  builder.add_item = add_item;
  builder.supports = supports;

  /* ---- a real parameter ------------------------------------------------- */
  {
    clap_context_menu_target_t t;
    t.kind = CLAP_CONTEXT_MENU_TARGET_KIND_PARAM;
    t.id   = HZ_WAVE_STEPS;
    g_items = 0;
    const bool ok = cm->populate(hz_plugin, &t, &builder);
    hz_checkf(ok, "populating for a real parameter succeeds", "%d item(s) added", g_items);
  }

  /* ---- a parameter that does not exist ---------------------------------- */
  /* A host may ask about anything. Answering safely matters more than
     answering usefully. */
  {
    clap_context_menu_target_t t;
    t.kind = CLAP_CONTEXT_MENU_TARGET_KIND_PARAM;
    t.id   = 9999;
    const bool ok = cm->populate(hz_plugin, &t, &builder);
    hz_check(ok, "an unknown parameter id is handled, not refused", "");
  }

  /* ---- the global menu, and a null target -------------------------------- */
  {
    clap_context_menu_target_t t;
    t.kind = CLAP_CONTEXT_MENU_TARGET_KIND_GLOBAL;
    t.id   = 0;
    const bool a = cm->populate(hz_plugin, &t, &builder);
    const bool b = cm->populate(hz_plugin, NULL, &builder);
    hz_checkf(a && b, "a global or null target is handled", "global %d, null %d", a, b);
  }

  /* ---- perform, with nothing to perform ---------------------------------- */
  /* We contribute no items, so every action id is one we did not issue and
     must be declined rather than acted on. */
  {
    clap_context_menu_target_t t;
    t.kind = CLAP_CONTEXT_MENU_TARGET_KIND_PARAM;
    t.id   = HZ_WAVE_STEPS;
    const clap_plugin_params_t* pp =
      (const clap_plugin_params_t*)hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);
    double before = 0; pp->get_value(hz_plugin, HZ_WAVE_STEPS, &before);
    const bool did = cm->perform(hz_plugin, &t, 0);
    double after = 0; pp->get_value(hz_plugin, HZ_WAVE_STEPS, &after);
    hz_checkf(!did && before == after,
              "an action we never offered is declined, and changes nothing",
              "returned %d, value %.4f -> %.4f", did, before, after);
  }

  /* ---- a null builder ---------------------------------------------------- */
  {
    clap_context_menu_target_t t;
    t.kind = CLAP_CONTEXT_MENU_TARGET_KIND_PARAM;
    t.id   = HZ_WAVE_STEPS;
    const bool ok = cm->populate(hz_plugin, &t, NULL);
    hz_checkf(!ok, "a null builder is refused rather than dereferenced", "returned %d", ok);
  }

  hz_shutdown();
  return hz_report();
}
