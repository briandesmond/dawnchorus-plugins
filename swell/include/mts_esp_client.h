#pragma once

#include "types.h"

#ifdef ENABLE_MTS_ESP
#include "libMTSClient.h"
#endif

namespace Arpeggio {

// Client-side wrapper around MTS-ESP. Degrades to 12-TET when no master is present.
class MTSESPClient {
public:
  MTSESPClient();
  ~MTSESPClient();

  void initialize();
  void deinitialize();

  bool isConnected() const;
  double getNoteFrequency(uint8_t midiNote);
  bool shouldFilterNote(uint8_t midiNote) const;

private:
#ifdef ENABLE_MTS_ESP
  MTSClient* mtsClient;
#endif
  bool enabled;
};

} // namespace Arpeggio
