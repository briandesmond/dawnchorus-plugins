// Our items on the HOST's menu for a control (CLAP context-menu extension).
//
// Right-clicking a control in the editor asks the host to show its own menu
// for that parameter (automation, modulation, controller mapping). The page
// names the items it wants added at the same moment (seabed/ui/core.js,
// hostMenu): Randomize This, Vary This, Copy to All Lanes. The plugin keeps
// them here until the host builds the menu, adds them under the host's own,
// and when one is picked hands the choice back to the page, which does the
// work: the Randomize walk and the lane links live in the page.
//
// So items appear only on a menu opened from the editor. A menu the host
// opens elsewhere (its own device panel) gets none, which is honest: there
// may be no page to do the work. Hosts that ignore plugin items show their
// own menu exactly as before.
//
// Main thread only: populate, perform and the page's message all arrive there.
#pragma once
#include <clap/clap.h>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace seabed {

class KnobMenu {
public:
  static constexpr int MAX = 8;

  // A new menu is being asked for: forget the last one's items. hostId is
  // the id the host knows the parameter by; pageId the one the page uses,
  // which differs in Shoal (index vs stable id, parameters.h stableId).
  void begin(uint32_t hostId, uint32_t pageId) { param_ = hostId; page_ = pageId; count_ = 0; }
  void begin(uint32_t id) { begin(id, id); }
  void add(uint32_t action, const char* title) {
    if (count_ >= MAX || !title || !*title) return;
    action_[count_] = action;
    snprintf(title_[count_], sizeof title_[count_], "%s", title);
    count_++;
  }

  bool populate(const clap_context_menu_target_t* target,
                const clap_context_menu_builder_t* builder) const {
    // Checked even with nothing to add: a null builder is harmless while the
    // list is empty and a crash the moment it is not.
    if (!builder || !builder->add_item) return false;
    if (!mine(target) || count_ == 0) return true;
    if (!builder->supports || builder->supports(builder, CLAP_CONTEXT_MENU_ITEM_SEPARATOR))
      builder->add_item(builder, CLAP_CONTEXT_MENU_ITEM_SEPARATOR, nullptr);
    for (int i = 0; i < count_; i++) {
      clap_context_menu_entry_t e{};
      e.label = title_[i];
      e.is_enabled = true;
      e.action_id = action_[i];
      builder->add_item(builder, CLAP_CONTEXT_MENU_ITEM_ENTRY, &e);
    }
    return true;
  }

  // The page call that does the picked item, or false if it is not ours.
  bool perform(const clap_context_menu_target_t* target, clap_id action,
               char* js, size_t n) const {
    if (!mine(target) || !js || n == 0) return false;
    for (int i = 0; i < count_; i++)
      if (action_[i] == action) {
        snprintf(js, n, "Seabed.knobAction(%u,%u);", page_, (unsigned)action);
        return true;
      }
    return false;
  }

private:
  bool mine(const clap_context_menu_target_t* t) const {
    return t && t->kind == CLAP_CONTEXT_MENU_TARGET_KIND_PARAM && t->id == param_;
  }
  uint32_t param_ = UINT32_MAX, page_ = UINT32_MAX;
  int count_ = 0;
  uint32_t action_[MAX] = {};
  char title_[MAX][64] = {};
};

}  // namespace seabed
