#pragma once
// The three functions behind clap_entry. They live in processor.cpp, inside
// the static library every format links; entry.cpp exports them as clap_entry
// from each bundle (CLAP, VST3, AU) that clap-wrapper builds.
namespace Shoal {
bool entryInit(const char* path);
void entryDeinit();
const void* entryGetFactory(const char* id);
}
