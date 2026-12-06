#pragma once

#include "DetectionCommon.h"

#include <cstdint>
#include <vector>

namespace colourbot {

struct TrackedTarget {
	Vector2 screenPos{0, 0};    // absolute pixel coords in frame buffer
	Vector2 relativePos{0, 0};  // relative to crosshair center
	bool valid{false};
	int missedFrames{0};        // consecutive frames target not found at last pos
};

class CpuDetector {
public:
	using PixelBuffer = const std::uint8_t*;

	void ResetSingleTarget() noexcept;
	void ResetProgressiveTrack() noexcept;

	[[nodiscard]] bool FirstColor(PixelBuffer data, int height, int width, int rowPitch, int trueX, int trueY, TargetColor colorMode, Vector2& targetOut) const;
	[[nodiscard]] bool CustomPriority(PixelBuffer data, int height, int width, int rowPitch, int trueX, int trueY, TargetColor colorMode, Vector2& targetOut) const;
	[[nodiscard]] bool SingleTargetPriority(
		PixelBuffer data,
		int height,
		int width,
		int rowPitch,
		int trueX,
		int trueY,
		int checkingRangeSingleTarget,
		float speed,
		TargetColor colorMode,
		Vector2& targetOut);
	[[nodiscard]] bool ProgressiveTrack(
		PixelBuffer data,
		int height,
		int width,
		int rowPitch,
		int trueX,
		int trueY,
		TargetColor colorMode,
		Vector2& targetOut);

	// GPU integration: feed GPU detection result into progressive tracking state
	void FeedGpuResult(const Vector2& gpuRelativeTarget, int frameWidth, int frameHeight);
	void GetTrackedRelativePos(Vector2& out) const noexcept;
	[[nodiscard]] bool GetTrackedGracePos(Vector2& out) noexcept;

private:
	static void CollectPurpleCandidates(PixelBuffer data, int rowPitch, int halfWidth, int halfHeight, const ScanBounds& bounds, TargetColor colorMode, std::vector<Vector2>& out);
	static bool PickPriorityTarget(std::vector<Vector2>& candidates, int trueX, int trueY, Vector2& targetOut);

	bool notFirstRunSingleTarget_{ false };
	Vector2 saveLastLocation_{ 0, 0 };

	TrackedTarget tracked_;
};

} // namespace colourbot

