#pragma once

#include "types.h"
#include <array>
#include <cstddef>

namespace Swell {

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
  // Rate index (0 = 1/1 .. 6 = 1/64) as the step length of a whole note.
  static double rateBeats(double index);
  // A value saved by state version 2 or older (or preset file version 1),
  // in the scale this parameter has now.
  static double fromVersion2(uint32_t paramId, double v);
  // A choice with a name for every value (Rate, Division, Cycle, Rotate, Jump
  // Direction, the switches): CLAP_PARAM_IS_ENUM.
  static bool isEnum(uint32_t paramId);

  static double normalize(uint32_t paramId, double value);
  static double denormalize(uint32_t paramId, double normalized);

  static void valueToString(uint32_t paramId, double value, char* out, size_t outSize);
  static bool stringToValue(uint32_t paramId, const char* str, double& outValue);

private:
  static std::array<ParamInfo, TOTAL_PARAMS> paramInfos;
  static void initializeParams();
};

} // namespace Swell
