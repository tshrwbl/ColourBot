#include "CpuDetector.h"

#include <algorithm>
#include <climits>
#include <cmath>

namespace colourbot {

void CpuDetector::ResetSingleTarget() noexcept {
	notFirstRunSingleTarget_ = false;
	saveLastLocation_ = Vector2(0, 0);
}

bool CpuDetector::FirstColor(PixelBuffer data, int height, int width, int rowPitch, int trueX, int trueY, TargetColor colorMode, Vector2& targetOut) const {
	const int halfWidth = width / 2;
	const int halfHeight = height / 2;
	const auto bounds = MakeBounds(halfWidth, halfHeight, trueX, trueY, width, height);

	for (int y = bounds.minY; y < bounds.maxY; ++y) {
		const auto* pixel = data + (static_cast<size_t>(y) * static_cast<size_t>(rowPitch)) + (static_cast<size_t>(bounds.minX) * kPixelStride);
		for (int x = bounds.minX; x < bounds.maxX; ++x) {
			if (IsTargetColor(pixel[2], pixel[1], pixel[0], colorMode)) {
				targetOut = Vector2(x - halfWidth, y - halfHeight);
				return true;
			}
			pixel += kPixelStride;
		}
	}
	return false;
}

bool CpuDetector::CustomPriority(PixelBuffer data, int height, int width, int rowPitch, int trueX, int trueY, TargetColor colorMode, Vector2& targetOut) const {
	thread_local std::vector<Vector2> candidates;
	if (candidates.capacity() < 4096) {
		candidates.reserve(4096);
	}
	candidates.clear();

	const int halfWidth = width / 2;
	const int halfHeight = height / 2;
	const auto bounds = MakeBounds(halfWidth, halfHeight, trueX, trueY, width, height);
	CollectPurpleCandidates(data, rowPitch, halfWidth, halfHeight, bounds, colorMode, candidates);
	return PickPriorityTarget(candidates, trueX, trueY, targetOut);
}

bool CpuDetector::SingleTargetPriority(
	PixelBuffer data,
	int height,
	int width,
	int rowPitch,
	int trueX,
	int trueY,
	int checkingRangeSingleTarget,
	float speed,
	TargetColor colorMode,
	Vector2& targetOut) {
	thread_local std::vector<Vector2> candidates;
	if (candidates.capacity() < 4096) {
		candidates.reserve(4096);
	}
	candidates.clear();

	const int halfWidth = width / 2;
	const int halfHeight = height / 2;

	if (!notFirstRunSingleTarget_) {
		const auto bounds = MakeBounds(halfWidth, halfHeight, trueX, trueY, width, height);
		CollectPurpleCandidates(data, rowPitch, halfWidth, halfHeight, bounds, colorMode, candidates);
	}
	else {
		const int lastX = static_cast<int>((saveLastLocation_.x * (1.0f - speed)) + halfWidth);
		const int lastY = static_cast<int>((saveLastLocation_.y * (1.0f - speed)) + halfHeight);
		const auto bounds = MakeBounds(lastX, lastY, checkingRangeSingleTarget, checkingRangeSingleTarget, width, height);
		CollectPurpleCandidates(data, rowPitch, halfWidth, halfHeight, bounds, colorMode, candidates);
	}

	if (!PickPriorityTarget(candidates, trueX, trueY, targetOut)) {
		notFirstRunSingleTarget_ = false;
		return false;
	}

	saveLastLocation_ = targetOut;
	notFirstRunSingleTarget_ = true;
	return true;
}

void CpuDetector::CollectPurpleCandidates(PixelBuffer data, int rowPitch, int halfWidth, int halfHeight, const ScanBounds& bounds, TargetColor colorMode, std::vector<Vector2>& out) {
	for (int y = bounds.minY; y < bounds.maxY; ++y) {
		const auto* pixel = data + (static_cast<size_t>(y) * static_cast<size_t>(rowPitch)) + (static_cast<size_t>(bounds.minX) * kPixelStride);
		for (int x = bounds.minX; x < bounds.maxX; ++x) {
			if (IsTargetColor(pixel[2], pixel[1], pixel[0], colorMode)) {
				out.emplace_back(x - halfWidth, y - halfHeight);
			}
			pixel += kPixelStride;
		}
	}
}

bool CpuDetector::PickPriorityTarget(std::vector<Vector2>& candidates, int trueX, int trueY, Vector2& targetOut) {
	constexpr int maxCount = 5;
	constexpr int forbiddenDistance = 100;
	constexpr int forbiddenDistanceSq = forbiddenDistance * forbiddenDistance;

	if (candidates.empty()) {
		return false;
	}

	std::sort(candidates.begin(), candidates.end(), [](const Vector2& lhs, const Vector2& rhs) {
		return lhs.y < rhs.y;
	});

	std::vector<Vector2> forbidden;
	forbidden.reserve(maxCount + 1);
	for (const auto& current : candidates) {
		if (std::abs(current.x) > trueX || std::abs(current.y) > trueY) {
			continue;
		}

		bool canUpdate = true;
		for (const auto& existing : forbidden) {
			const auto merged = current + existing;
			if (merged.LenSq() < forbiddenDistanceSq || std::abs(current.x + existing.x) < forbiddenDistance) {
				canUpdate = false;
				break;
			}
		}

		if (canUpdate) {
			forbidden.push_back(current);
			if (static_cast<int>(forbidden.size()) > maxCount) {
				break;
			}
		}
	}

	if (forbidden.empty()) {
		return false;
	}

	const auto best = std::min_element(forbidden.begin(), forbidden.end(), [](const Vector2& lhs, const Vector2& rhs) {
		return lhs.LenSq() < rhs.LenSq();
	});
	targetOut = *best;
	return true;
}

void CpuDetector::ResetProgressiveTrack() noexcept {
	tracked_.valid = false;
	tracked_.missedFrames = 0;
	tracked_.screenPos = Vector2(0, 0);
	tracked_.relativePos = Vector2(0, 0);
}

bool CpuDetector::ProgressiveTrack(
	PixelBuffer data,
	int height,
	int width,
	int rowPitch,
	int trueX,
	int trueY,
	TargetColor colorMode,
	Vector2& targetOut)
{
	static constexpr int kScanRadii[] = { 5, 10, 15, 20, 25 };

	const int halfWidth = width / 2;
	const int halfHeight = height / 2;

	// PHASE 1 + 2: If we have a tracked target, try re-acquiring near last position
	if (tracked_.valid) {
		const int sx = tracked_.screenPos.x;
		const int sy = tracked_.screenPos.y;

		// Phase 1: Check exact pixel — zero jitter on stationary targets
		if (sx >= 0 && sx < width && sy >= 0 && sy < height) {
			const auto* pixel = data + (static_cast<size_t>(sy) * static_cast<size_t>(rowPitch)) + (static_cast<size_t>(sx) * kPixelStride);
			if (IsTargetColor(pixel[2], pixel[1], pixel[0], colorMode)) {
				targetOut = Vector2(sx - halfWidth, sy - halfHeight);
				tracked_.relativePos = targetOut;
				tracked_.missedFrames = 0;
				return true;
			}
		}

		// Phase 2: Progressive radial expansion
		for (int radius : kScanRadii) {
			const auto searchBounds = MakeBounds(sx, sy, radius, radius, width, height);

			Vector2 bestCandidate;
			int bestDistSq = INT_MAX;
			bool found = false;

			for (int y = searchBounds.minY; y < searchBounds.maxY; ++y) {
				const auto* pixel = data + (static_cast<size_t>(y) * static_cast<size_t>(rowPitch)) + (static_cast<size_t>(searchBounds.minX) * kPixelStride);
				for (int x = searchBounds.minX; x < searchBounds.maxX; ++x) {
					if (IsTargetColor(pixel[2], pixel[1], pixel[0], colorMode)) {
						const int dx = x - sx;
						const int dy = y - sy;
						const int distSq = dx * dx + dy * dy;
						if (distSq < bestDistSq) {
							bestDistSq = distSq;
							bestCandidate = Vector2(x, y);
							found = true;
						}
					}
					pixel += kPixelStride;
				}
			}

			if (found) {
				tracked_.screenPos = bestCandidate;
				targetOut = Vector2(bestCandidate.x - halfWidth, bestCandidate.y - halfHeight);
				tracked_.relativePos = targetOut;
				tracked_.missedFrames = 0;
				return true;
			}
		}

		// All progressive radii failed — grace period before declaring loss
		tracked_.missedFrames++;
		if (tracked_.missedFrames > 3) {
			tracked_.valid = false;
		} else {
			// Use last known position during grace period (hold steady)
			targetOut = tracked_.relativePos;
			return true;
		}
	}

	// PHASE 3: Full global scan — first detection or target truly lost
	thread_local std::vector<Vector2> candidates;
	if (candidates.capacity() < 4096) {
		candidates.reserve(4096);
	}
	candidates.clear();

	const auto bounds = MakeBounds(halfWidth, halfHeight, trueX, trueY, width, height);
	CollectPurpleCandidates(data, rowPitch, halfWidth, halfHeight, bounds, colorMode, candidates);

	if (!PickPriorityTarget(candidates, trueX, trueY, targetOut)) {
		return false;
	}

	// Lock on: save absolute screen position for next frame
	tracked_.screenPos = Vector2(targetOut.x + halfWidth, targetOut.y + halfHeight);
	tracked_.relativePos = targetOut;
	tracked_.valid = true;
	tracked_.missedFrames = 0;
	return true;
}

void CpuDetector::FeedGpuResult(const Vector2& gpuRelativeTarget, int frameWidth, int frameHeight) {
	const int halfWidth = frameWidth / 2;
	const int halfHeight = frameHeight / 2;
	const int newScreenX = gpuRelativeTarget.x + halfWidth;
	const int newScreenY = gpuRelativeTarget.y + halfHeight;

	if (tracked_.valid) {
		// GPU found a target — check if it's near our tracked position
		const int dx = newScreenX - tracked_.screenPos.x;
		const int dy = newScreenY - tracked_.screenPos.y;
		const int distSq = dx * dx + dy * dy;

		if (distSq <= 25 * 25) {
			// Close enough to tracked position — smooth update (keeps pixel-lock stable)
			tracked_.screenPos = Vector2(newScreenX, newScreenY);
			tracked_.relativePos = gpuRelativeTarget;
			tracked_.missedFrames = 0;
			return;
		}
	}

	// New target or far from tracked — fresh lock-on
	tracked_.screenPos = Vector2(newScreenX, newScreenY);
	tracked_.relativePos = gpuRelativeTarget;
	tracked_.valid = true;
	tracked_.missedFrames = 0;
}

void CpuDetector::GetTrackedRelativePos(Vector2& out) const noexcept {
	if (tracked_.valid) {
		out = tracked_.relativePos;
	}
}

bool CpuDetector::GetTrackedGracePos(Vector2& out) noexcept {
	if (!tracked_.valid) {
		return false;
	}

	tracked_.missedFrames++;
	if (tracked_.missedFrames > 3) {
		tracked_.valid = false;
		return false;
	}

	// Hold last known position during grace period
	out = tracked_.relativePos;
	return true;
}

} // namespace colourbot
