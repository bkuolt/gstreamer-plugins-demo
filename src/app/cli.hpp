/**
 * @file cli.hpp
 * @brief Command-line option parsing for the standalone @c cvcam application.
 * @ingroup gstcv_app
 */

#pragma once

#include <string>

namespace cvcam {

/**
 * @brief Parsed runtime configuration for headless CLI and Qt6/QML GUI modes of @c cvcam.
 */
struct AppConfig {
    std::string input_device = "/dev/video0"; ///< Input V4L2 device path.
    std::string test_pattern;                 ///< Non-empty selects @c videotestsrc pattern.
    int width = 1280;                         ///< Capture frame width in pixels.
    int height = 720;                         ///< Capture frame height in pixels.
    int fps = 30;                             ///< Capture framerate in frames per second.
    int num_buffers = -1; ///< Optional @c videotestsrc buffer limit (@c -1 = unlimited).

    std::string output_device = "/dev/video10"; ///< Output V4L2 loopback device path.
    std::string sink_format = "YUY2"; ///< Output pixel format (@c YUY2, @c I420, or @c NV12).
    bool use_fakesink = false;        ///< Send output to @c fakesink instead of @c v4l2sink.
    bool preview = false;             ///< Attach an @c autovideosink preview tee branch.

    std::string kernel = "sharpen"; ///< Kernel preset (@c sharpen|edge|emboss|blur|identity|none).
    std::string matrix;             ///< Optional custom 3x3 or 5x5 convolution matrix string.
    double strength = 1.0;          ///< Kernel blend strength in @c [0.0, 1.0].
    double split = 0.0;             ///< Before/after split position in @c [0.0, 1.0].

    bool peaking = false;                ///< Enable @c cvfocus peaking overlay.
    std::string peaking_color = "green"; ///< Focus peaking highlight color.

    bool motion = false;         ///< Enable @c cvmotion contour detector.
    unsigned int min_area = 500; ///< Minimum motion contour area in pixels.

    bool hud = true;        ///< Enable @c cvoverlay telemetry HUD.
    bool grid = false;      ///< Enable rule-of-thirds composition grid.
    bool crosshair = false; ///< Enable center crosshair.
    bool histogram = false; ///< Enable 32-bin RGB histogram.
    std::string title;      ///< Custom HUD title text.

    bool headless = false;     ///< Run pure GStreamer CLI pipeline without Qt GUI.
    bool gui_smoke = false;    ///< Run QML offscreen self-test and exit.
    bool list_devices = false; ///< Print accessible V4L2 devices and exit.
    bool show_help = false;    ///< Print usage help and exit.
};

/**
 * @brief Parses command-line arguments into @p cfg using locale-independent @c std::from_chars.
 * @param argc Argument count from @c main().
 * @param argv Argument vector from @c main().
 * @param[out] cfg Configuration struct populated with parsed values.
 * @param[out] error_msg Human-readable error message populated on failure.
 * @return @c true on valid arguments, @c false on parse or range error.
 */
[[nodiscard]] bool parse_cli(int argc, char* argv[], AppConfig& cfg, std::string& error_msg);

/**
 * @brief Prints formatted CLI usage instructions to @c std::cout.
 * @param prog_name Executable name (typically @c argv[0]).
 */
void print_help(const char* prog_name);

} // namespace cvcam
