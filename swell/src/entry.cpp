// The one symbol a host looks up by name, so it must have default visibility
// even though everything else is built -fvisibility=hidden.
#include <clap/clap.h>
#include "entry.h"

extern "C" CLAP_EXPORT const clap_plugin_entry clap_entry = {
  CLAP_VERSION_INIT,
  Arpeggio::entry_init,
  Arpeggio::entry_deinit,
  Arpeggio::entry_get_factory
};
