#pragma once

#include "shared/config.hpp"
#include "shared/recording_indicator.hpp"

#include <hyprutils/os/FileDescriptor.hpp>

#include <string>

namespace hyprcapture {

struct LaunchRequest {
    CaptureDefaults defaults;
    CaptureMode     requestedMode = CaptureMode::Region;
    bool            quick = false;
    bool            record = false;
    bool            recordActive = false;
};

struct LaunchResult {
    bool        success = false;
    std::string error;
};

LaunchResult launchHelper(const LaunchRequest& request);
LaunchResult launchRecordingResultHelper(const CaptureDefaults& defaults, const std::string& outputPath);
LaunchResult launchRecordingTranscodeHelper(const CaptureDefaults& defaults,
                                            const std::string&     inputPath,
                                            const std::string&     outputPath,
                                            bool                  preserveAlpha,
                                            int                   durationMs);
LaunchResult launchRecordingIndicatorHelper(const CaptureDefaults& defaults, const IndicatorPlacement& placement, Hyprutils::OS::CFileDescriptor& lifeline);

} // namespace hyprcapture
