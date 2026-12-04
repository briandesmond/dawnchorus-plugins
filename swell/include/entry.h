#pragma once
// The three functions behind clap_entry. They live in processor.cpp, inside
// the static library every format links; entry.cpp exports them as clap_entry
// from each bundle (CLAP, VST3, AU) that clap-wrapper builds.
namespace Arpeggio {
bool entry_init(const char* path);
void entry_deinit();
const void* entry_get_factory(const char* factory_id);
}
