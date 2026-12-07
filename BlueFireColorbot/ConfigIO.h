#pragma once

#include <array>
#include <string_view>
#include "DetectionCommon.h"

namespace colourbot {

struct ConfigData {
	float speed{};
	int maxX{};
	int maxY{};
	std::array<int, 2> offset{};
	bool flickAim{};
	int flickAimTime{};
	int full360{};
	int sortingCounter{};
	int checkingRangeSingleTarget{ 20 };
	int holdKey{};
	bool isHold{};
	bool humanizer{};
	int bezierJitter{};
	float fittsMultiplier{};
	int bezierUpdateRate{ 15 };
	TargetColor targetColor{TargetColor::Purple};
	bool triggerBot{ false };
	bool triggerBotOnly{ false };
	int triggerHoldMs{ 20 };
	int triggerSleepMs{ 100 };
};

bool LoadConfigFile(std::string_view filePath, ConfigData& data);
bool SaveConfigFile(std::string_view filePath, const ConfigData& data, int holdKeyIndex, const int* holdKeyCodes, int holdKeyCount);

} // namespace colourbot

