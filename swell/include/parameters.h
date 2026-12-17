#pragma once

#include "types.h"
#include <array>
#include <cstddef>

namespace Arpeggio {

struct ParamInfo {
  const char* id;
  const char* name;
  const char* moduleName;
  double defaultValue;
  double minValue;
  double maxValue;
  bool isStepped;
};

class ParameterManager {
public:
  static constexpr int TOTAL_PARAMS = static_cast<int>(ParamID::PARAM_COUNT);

  static const ParamInfo& getInfo(uint32_t id);
  static uint32_t getCount() { return TOTAL_PARAMS; }
  // Rate, snapped to the nearest of the seven the window offers (1/1..1/64).
  static double snapRate(double value);

  static double normalize(uint32_t paramId, double value);
  static double denormalize(uint32_t paramId, double normalized);

  static void valueToString(uint32_t paramId, double value, char* out, size_t outSize);
  static bool stringToValue(uint32_t paramId, const char* str, double& outValue);

private:
  static std::array<ParamInfo, TOTAL_PARAMS> paramInfos;
  static void initializeParams();
};

} // namespace Arpeggio
