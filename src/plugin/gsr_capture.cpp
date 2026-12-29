#include "plugin/gsr_capture.hpp"

#include <algorithm>
#include <cmath>

namespace hyprcapture {
namespace {

constexpr int    H264_MAX_DIMENSION = 4096;
constexpr int    DEFAULT_MAX_DIMENSION = 8192;
constexpr double FLOAT_SCALE_TOLERANCE = 0.01;

struct Slice {
    int left;
    int top;
    int right;
    int bottom;
};

int videoPixels(int logical, double scale) {
    return static_cast<int>(std::floor(logical * scale + FLOAT_SCALE_TOLERANCE));
}

int evenVideoPixels(int logical, double scale) {
    return std::max(2, videoPixels(logical, scale) & ~1);
}

} // namespace

std::vector<std::string> gsrCaptureArguments(const Rect& geometry, std::span<const GsrMonitor> monitors, std::string_view codec) {
    if (geometry.width <= 0.0 || geometry.height <= 0.0)
        return {"-w", "screen"};

    const int x = std::lround(geometry.x);
    const int y = std::lround(geometry.y);
    const int width = std::max(1L, std::lround(geometry.width));
    const int height = std::max(1L, std::lround(geometry.height));

    std::vector<Slice> slices;
    double             scale = 0.0;
    for (const auto& [bounds, monitorScale] : monitors) {
        const Slice slice{.left = std::max(x, static_cast<int>(std::lround(bounds.x))),
                          .top = std::max(y, static_cast<int>(std::lround(bounds.y))),
                          .right = std::min(x + width, static_cast<int>(std::lround(bounds.x + bounds.width))),
                          .bottom = std::min(y + height, static_cast<int>(std::lround(bounds.y + bounds.height)))};
        if (slice.right <= slice.left || slice.bottom <= slice.top)
            continue;
        slices.push_back(slice);
        scale = std::max(scale, monitorScale);
    }
    if (scale <= 0.0)
        scale = 1.0;
    const int maxDimension = codec == "h264" ? H264_MAX_DIMENSION : DEFAULT_MAX_DIMENSION;
    scale = std::min(scale, static_cast<double>(maxDimension) / std::max(width, height));

    std::string sources;
    for (const auto& slice : slices) {
        const int videoX = videoPixels(slice.left - x, scale);
        const int videoY = videoPixels(slice.top - y, scale);
        if (!sources.empty())
            sources += '|';
        sources += std::to_string(slice.right - slice.left) + "x" + std::to_string(slice.bottom - slice.top) + "+" + std::to_string(slice.left) + "+" +
            std::to_string(slice.top) + ";x=" + std::to_string(videoX) + ";y=" + std::to_string(videoY) +
            ";width=" + std::to_string(std::max(1, videoPixels(slice.right - x, scale) - videoX)) +
            ";height=" + std::to_string(std::max(1, videoPixels(slice.bottom - y, scale) - videoY)) + ";halign=start;valign=start";
    }
    return {"-w", sources, "-s", std::to_string(evenVideoPixels(width, scale)) + "x" + std::to_string(evenVideoPixels(height, scale))};
}

}
