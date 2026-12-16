/* Does the plugin tell the host when something goes wrong?
 *
 * Two extensions only earn their place together. clap.thread-check answers
 * "am I on the thread the format promised", and clap.log is how the answer
 * gets somewhere a person can read it -- CLAP_LOG_HOST_MISBEHAVING exists for
 * precisely that. Implementing either without the other is ceremony, which is
 * what this plugin had: thread-check was written and never called, and the
 * three paths where a project silently loses every setting said nothing at all.
 *
 * That silence cost real time. When a duplicated track came up on the defaults
 * there was nothing anywhere to say whether the state had been rejected or
 * never arrived, and the answer had to be guessed at instead of read.
 *
 * The plugin is linked in directly, as in flush.cpp: these are C++ methods and
 * the fake host has to lie about the thread, which no dlopened bundle can be
 * made to do from outside.
 */
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <string>
#include <vector>
#include "plugin.h"

namespace Arpeggio { namespace gui {
Gui* create(SwellPlugin*) { return nullptr; }
void destroy(Gui*) {}
void park(Gui*) {}
void resume(Gui*) {}
bool setParent(Gui*, void*) { return false; }
void setSize(Gui*, uint32_t, uint32_t) {}
void setGround(Gui*, int, int, int) {}
void show(Gui*) {}
void hide(Gui*) {}
void eval(Gui*, const char*) {}
}}

using namespace Arpeggio;

static int passed = 0, failed = 0;
static void check(bool ok, const char* what, const char* fmt, ...) {
  va_list ap; va_start(ap, fmt);
  char detail[400]; vsnprintf(detail, sizeof detail, fmt, ap); va_end(ap);
  printf("  %-4s %-54s %s\n", ok ? "ok" : "FAIL", what, detail);
  ok ? passed++ : failed++;
}

// --- a host that listens, and can lie about the thread ----------------------
struct Line { clap_log_severity sev; std::string text; };
static std::vector<Line> logged;
static bool pretendMainThread = true;

static void on_log(const clap_host_t*, clap_log_severity sev, const char* msg) {
  logged.push_back({sev, msg ? msg : ""});
}
static const clap_host_log_t HOST_LOG = { on_log };

static bool on_is_main_thread(const clap_host_t*) { return pretendMainThread; }
static bool on_is_audio_thread(const clap_host_t*) { return !pretendMainThread; }
static const clap_host_thread_check_t HOST_THREAD = {
  on_is_main_thread, on_is_audio_thread
};

static const void* host_ext(const clap_host_t*, const char* id) {
  if (strcmp(id, CLAP_EXT_LOG) == 0)          return &HOST_LOG;
  if (strcmp(id, CLAP_EXT_THREAD_CHECK) == 0) return &HOST_THREAD;
  return nullptr;
}

// Did anything logged at `sev` mention `needle`?
static bool sawAt(clap_log_severity sev, const char* needle) {
  for (const auto& l : logged)
    if (l.sev == sev && l.text.find(needle) != std::string::npos) return true;
  return false;
}
static const char* firstText() { return logged.empty() ? "(nothing logged)"
                                                       : logged[0].text.c_str(); }

// --- a state blob we control ------------------------------------------------
static unsigned char blob[4096];
static uint32_t blobLen, blobRead;
static int64_t st_read(const clap_istream_t*, void* buf, uint64_t n) {
  uint64_t left = blobLen - blobRead; if (n > left) n = left;
  memcpy(buf, blob + blobRead, (size_t)n); blobRead += (uint32_t)n;
  return (int64_t)n;
}

int main() {
  clap_host_t host{};
  host.clap_version = CLAP_VERSION_INIT;
  host.name = "hostlog-probe"; host.vendor = "t"; host.url = "t"; host.version = "1";
  host.get_extension = host_ext;

  SwellPlugin plug(&host);
  plug.init();

  /* ---- 1. a state from another build says so, and does not go quiet ------ */
  /* Falling back to defaults here is deliberate: returning false made Bitwig
     mark the plugin broken for every project that held an older blob. But the
     fallback throws away every setting, and doing that in silence is how you
     get "the duplicate came up on the defaults" with nothing to read. */
  logged.clear();
  memset(blob, 0, sizeof blob);
  const uint32_t wrongMagic = 0xDEADBEEF, count = 4;
  memcpy(blob, &wrongMagic, 4); memcpy(blob + 4, &count, 4);
  blobLen = 8 + 4 * sizeof(double); blobRead = 0;
  clap_istream_t is1{ nullptr, st_read };
  const bool r1 = plug.stateLoad(&is1);
  check(r1 && sawAt(CLAP_LOG_WARNING, "back to its default"),
        "a state it cannot read is reported, not swallowed",
        "%zu line(s): %s", logged.size(), firstText());

  /* ---- 2. and says WHICH failure it was ---------------------------------- */
  check(sawAt(CLAP_LOG_WARNING, "different version"),
        "and names the reason, so it is actionable", "%s", firstText());

  /* ---- 3. an empty state is a different failure -------------------------- */
  logged.clear();
  blobLen = 0; blobRead = 0;
  clap_istream_t is2{ nullptr, st_read };
  const bool r2 = plug.stateLoad(&is2);
  check(!r2 && sawAt(CLAP_LOG_WARNING, "empty state"),
        "an empty state is reported separately", "returned %s, %s",
        r2 ? "true" : "false", firstText());

  /* ---- 4. a preset that will not load names the file --------------------- */
  logged.clear();
  const bool r3 = plug.loadPresetFile("/nonexistent/Nope.swell");
  check(!r3 && sawAt(CLAP_LOG_WARNING, "Nope.swell"),
        "a preset that fails to load names the file", "%s", firstText());

  /* ---- 5. the thread contract, which is what thread-check is FOR --------- */
  /* paramValues is written here and read by the audio thread, guarded only by
     CLAP's promise that state.load is main-thread. If a host breaks that, this
     is the one call in the format that can notice. */
  logged.clear();
  pretendMainThread = false;
  blobLen = 0; blobRead = 0;
  clap_istream_t is3{ nullptr, st_read };
  plug.stateLoad(&is3);
  check(sawAt(CLAP_LOG_HOST_MISBEHAVING, "off the main thread"),
        "a host calling state.load off the main thread is called out",
        "%s", firstText());
  check(sawAt(CLAP_LOG_HOST_MISBEHAVING, "state.load"),
        "and the message names the call", "%s", firstText());

  /* ---- 6. and stays quiet when the host behaves -------------------------- */
  logged.clear();
  pretendMainThread = true;
  plug.loadPresetFile("/nonexistent/Quiet.swell");
  bool anyMisbehave = false;
  for (const auto& l : logged)
    if (l.sev == CLAP_LOG_HOST_MISBEHAVING) anyMisbehave = true;
  check(!anyMisbehave, "and never cries misbehaviour at a well-behaved host",
        "%zu line(s), none of them misbehaviour", logged.size());

  printf("\n%-5s %d checks, %d failed\n", failed ? "FAIL" : "OK",
         passed + failed, failed);
  return failed ? 1 : 0;
}
