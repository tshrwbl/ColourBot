#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace colourbot {

constexpr int kPixelStride = 4;

struct Vector2 {
	int x;
	int y;
	constexpr Vector2(int xValue = 0, int yValue = 0) noexcept : x(xValue), y(yValue) {}
	[[nodiscard]] constexpr int LenSq() const noexcept {
		return (x * x) + (y * y);
	}
	[[nodiscard]] constexpr Vector2 operator+(const Vector2& rhs) const noexcept {
		return Vector2(x + rhs.x, y + rhs.y);
	}
};

struct ScanBounds {
	int minX;
	int maxX;
	int minY;
	int maxY;
};

enum class TargetColor : int {
	Purple = 0,
	DarkRed = 1
};

enum class GpuScoringMode : std::uint32_t {
	Closest = 0,
	ClosestCluster = 1,
	TopPriority = 2
};

struct GpuDetectionParams {
	ScanBounds bounds{};
	int centerX{};
	int centerY{};
	TargetColor colorMode{TargetColor::Purple};
	GpuScoringMode scoringMode{GpuScoringMode::Closest};
};

[[nodiscard]] inline ScanBounds MakeBounds(int centerX, int centerY, int rangeX, int rangeY, int width, int height) {
	const int boundedRangeX = (std::max)(0, rangeX);
	const int boundedRangeY = (std::max)(0, rangeY);
	return {
		(std::max)(0, centerX - boundedRangeX),
		(std::min)(width, centerX + boundedRangeX),
		(std::max)(0, centerY - boundedRangeY),
		(std::min)(height, centerY + boundedRangeY)
	};
}

[[nodiscard]] inline bool IsTargetColor(std::uint8_t red, std::uint8_t green, std::uint8_t blue, TargetColor colorMode) {
	if (colorMode == TargetColor::Purple) {
		if (green >= 170) {
			return false;
		}

		if (green >= 120) {
			return std::abs(int(red) - int(blue)) <= 8 &&
				red - green >= 50 &&
				blue - green >= 50 &&
				red >= 105 &&
				blue >= 105;
		}

		return std::abs(int(red) - int(blue)) <= 13 &&
			red - green >= 60 &&
			blue - green >= 60 &&
			red >= 110 &&
			blue >= 100;
	} else if (colorMode == TargetColor::DarkRed) {
		if (red < 55 || red > 95) return false;
		if (green > 45) return false;
		if (blue > 55) return false;

		if (std::abs(int(blue) - int(green)) > 15) return false;
		if (red - blue < 25) return false;
		if (red - green < 30) return false;

		return true;
	}
	
	return false;
}

} // namespace colourbot
