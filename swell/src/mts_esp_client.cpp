#include "mts_esp_client.h"

namespace Arpeggio {

MTSESPClient::MTSESPClient()
#ifdef ENABLE_MTS_ESP
  : mtsClient(nullptr), enabled(true)
#else
  : enabled(false)
#endif
{
}

MTSESPClient::~MTSESPClient() {
  deinitialize();
}

void MTSESPClient::initialize() {
#ifdef ENABLE_MTS_ESP
  if (enabled && mtsClient == nullptr) {
    mtsClient = MTS_RegisterClient();
  }
#endif
}

void MTSESPClient::deinitialize() {
#ifdef ENABLE_MTS_ESP
  if (mtsClient != nullptr) {
    MTS_DeregisterClient(mtsClient);
    mtsClient = nullptr;
  }
#endif
}

bool MTSESPClient::isConnected() const {
#ifdef ENABLE_MTS_ESP
  if (!enabled || mtsClient == nullptr) return false;
  return MTS_HasMaster(mtsClient);
#else
  return false;
#endif
}

double MTSESPClient::getNoteFrequency(uint8_t midiNote) {
#ifdef ENABLE_MTS_ESP
  if (enabled && mtsClient != nullptr) {
    return MTS_NoteToFrequency(mtsClient, static_cast<char>(midiNote), -1);
  }
#endif
  return midiNoteToFrequency(midiNote);
}

bool MTSESPClient::shouldFilterNote(uint8_t midiNote) const {
#ifdef ENABLE_MTS_ESP
  if (enabled && mtsClient != nullptr) {
    return MTS_ShouldFilterNote(mtsClient, static_cast<char>(midiNote), -1);
  }
#else
  (void)midiNote;
#endif
  return false;
}

} // namespace Arpeggio
