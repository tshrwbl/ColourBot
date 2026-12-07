#include "DetectionCommon.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {

[[nodiscard]] bool HasMatchedNeighbor(
	const std::uint8_t* mask,
	int width,
	int height,
	int x,
	int y) noexcept {
	for (int dy = -1; dy <= 1; ++dy) {
		const int ny = y + dy;
		if (ny < 0 || ny >= height) {
			continue;
		}
		const size_t rowOffset = static_cast<size_t>(ny) * static_cast<size_t>(width);
		for (int dx = -1; dx <= 1; ++dx) {
			if (dx == 0 && dy == 0) {
				continue;
			}
			const int nx = x + dx;
			if (nx < 0 || nx >= width) {
				continue;
			}
			if (mask[rowOffset + static_cast<size_t>(nx)] != 0) {
				return true;
			}
		}
	}
	return false;
}

} // namespace

extern "C" __declspec(dllexport) int FilterRgbBuffer(
	const std::uint8_t* rgbIn,
	std::uint8_t* rgbOut,
	int width,
	int height,
	int colorMode,
	int clustered,
	std::uint64_t* matchedOut) {
	if (rgbIn == nullptr || rgbOut == nullptr || width <= 0 || height <= 0) {
		return 1;
	}

	const size_t totalPixels = static_cast<size_t>(width) * static_cast<size_t>(height);
	const auto mode = static_cast<colourbot::TargetColor>(colorMode);

	std::vector<std::uint8_t> mask(totalPixels, 0);
	for (size_t i = 0; i < totalPixels; ++i) {
		const size_t base = i * 3U;
		if (colourbot::IsTargetColor(rgbIn[base + 0], rgbIn[base + 1], rgbIn[base + 2], mode)) {
			mask[i] = 1;
		}
	}

	std::memset(rgbOut, 0, totalPixels * 3U);

	std::uint64_t matched = 0;
	if (clustered == 0) {
		for (size_t i = 0; i < totalPixels; ++i) {
			if (mask[i] != 0) {
				const size_t base = i * 3U;
				rgbOut[base + 0] = rgbIn[base + 0];
				rgbOut[base + 1] = rgbIn[base + 1];
				rgbOut[base + 2] = rgbIn[base + 2];
				++matched;
			}
		}
	} else {
		for (int y = 0; y < height; ++y) {
			const size_t rowOffset = static_cast<size_t>(y) * static_cast<size_t>(width);
			for (int x = 0; x < width; ++x) {
				const size_t idx = rowOffset + static_cast<size_t>(x);
				if (mask[idx] != 0 && HasMatchedNeighbor(mask.data(), width, height, x, y)) {
					const size_t base = idx * 3U;
					rgbOut[base + 0] = rgbIn[base + 0];
					rgbOut[base + 1] = rgbIn[base + 1];
					rgbOut[base + 2] = rgbIn[base + 2];
					++matched;
				}
			}
		}
	}

	if (matchedOut != nullptr) {
		*matchedOut = matched;
	}
	return 0;
}
