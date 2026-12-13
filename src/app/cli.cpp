#include "app/cli.hpp"

#include <getopt.h>

#include <charconv>
#include <cmath>
#include <iostream>
#include <set>
#include <string_view>
#include <type_traits>

namespace cvcam {

namespace {

template <typename T> [[nodiscard]] bool parse_number(std::string_view sv, T& out) noexcept {
    if (sv.empty()) {
        return false;
    }
    T val{};
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
        return false;
    }
    if constexpr (std::is_floating_point_v<T>) {
        if (!std::isfinite(val)) {
            return false;
        }
    }
    out = val;
    return true;
}

enum OptId {
    OPT_INPUT = 1000,
    OPT_TEST_SRC,
    OPT_OUTPUT,
    OPT_SINK_FORMAT,
    OPT_WIDTH,
    OPT_HEIGHT,
    OPT_FPS,
    OPT_NUM_BUFFERS,
    OPT_KERNEL,
    OPT_MATRIX,
    OPT_STRENGTH,
    OPT_SPLIT,
    OPT_PEAKING,
    OPT_PEAKING_COLOR,
    OPT_MOTION,
    OPT_MIN_AREA,
    OPT_HUD,
    OPT_NO_HUD,
    OPT_GRID,
    OPT_CROSSHAIR,
    OPT_HISTOGRAM,
    OPT_TITLE,
    OPT_PREVIEW,
    OPT_FAKESINK,
    OPT_HEADLESS,
    OPT_GUI_SMOKE,
    OPT_LIST_DEVICES,
    OPT_HELP,
};

} // namespace

bool parse_cli(int argc, char* argv[], AppConfig& cfg, std::string& error_msg) {
    static const struct option long_opts[] = {
        {"input", required_argument, nullptr, OPT_INPUT},
        {"test-src", required_argument, nullptr, OPT_TEST_SRC},
        {"output", required_argument, nullptr, OPT_OUTPUT},
        {"sink-format", required_argument, nullptr, OPT_SINK_FORMAT},
        {"width", required_argument, nullptr, OPT_WIDTH},
        {"height", required_argument, nullptr, OPT_HEIGHT},
        {"fps", required_argument, nullptr, OPT_FPS},
        {"num-buffers", required_argument, nullptr, OPT_NUM_BUFFERS},
        {"kernel", required_argument, nullptr, OPT_KERNEL},
        {"matrix", required_argument, nullptr, OPT_MATRIX},
        {"strength", required_argument, nullptr, OPT_STRENGTH},
        {"split", required_argument, nullptr, OPT_SPLIT},
        {"peaking", no_argument, nullptr, OPT_PEAKING},
        {"peaking-color", required_argument, nullptr, OPT_PEAKING_COLOR},
        {"motion", no_argument, nullptr, OPT_MOTION},
        {"min-area", required_argument, nullptr, OPT_MIN_AREA},
        {"hud", no_argument, nullptr, OPT_HUD},
        {"no-hud", no_argument, nullptr, OPT_NO_HUD},
        {"grid", no_argument, nullptr, OPT_GRID},
        {"crosshair", no_argument, nullptr, OPT_CROSSHAIR},
        {"histogram", no_argument, nullptr, OPT_HISTOGRAM},
        {"title", required_argument, nullptr, OPT_TITLE},
        {"preview", no_argument, nullptr, OPT_PREVIEW},
        {"fakesink", no_argument, nullptr, OPT_FAKESINK},
        {"headless", no_argument, nullptr, OPT_HEADLESS},
        {"gui-smoke", no_argument, nullptr, OPT_GUI_SMOKE},
        {"list-devices", no_argument, nullptr, OPT_LIST_DEVICES},
        {"help", no_argument, nullptr, OPT_HELP},
        {nullptr, 0, nullptr, 0},
    };

    optind = 1;
    opterr = 0;

    int opt = 0;
    while ((opt = ::getopt_long(argc, argv, "h", long_opts, nullptr)) != -1) {
        switch (opt) {
        case 'h':
        case OPT_HELP:
            cfg.show_help = true;
            return true;
        case OPT_INPUT:
            cfg.input_device = optarg;
            break;
        case OPT_TEST_SRC:
            cfg.test_pattern = optarg;
            break;
        case OPT_OUTPUT:
            cfg.output_device = optarg;
            break;
        case OPT_SINK_FORMAT:
            cfg.sink_format = optarg;
            break;
        case OPT_WIDTH:
            if (!parse_number(optarg ? optarg : "", cfg.width)) {
                error_msg = "Invalid --width value";
                return false;
            }
            break;
        case OPT_HEIGHT:
            if (!parse_number(optarg ? optarg : "", cfg.height)) {
                error_msg = "Invalid --height value";
                return false;
            }
            break;
        case OPT_FPS:
            if (!parse_number(optarg ? optarg : "", cfg.fps)) {
                error_msg = "Invalid --fps value";
                return false;
            }
            break;
        case OPT_NUM_BUFFERS:
            if (!parse_number(optarg ? optarg : "", cfg.num_buffers)) {
                error_msg = "Invalid --num-buffers value";
                return false;
            }
            break;
        case OPT_KERNEL:
            cfg.kernel = optarg;
            break;
        case OPT_MATRIX:
            cfg.matrix = optarg;
            break;
        case OPT_STRENGTH:
            if (!parse_number(optarg ? optarg : "", cfg.strength)) {
                error_msg = "Invalid --strength value";
                return false;
            }
            break;
        case OPT_SPLIT:
            if (!parse_number(optarg ? optarg : "", cfg.split)) {
                error_msg = "Invalid --split value";
                return false;
            }
            break;
        case OPT_PEAKING:
            cfg.peaking = true;
            break;
        case OPT_PEAKING_COLOR:
            cfg.peaking_color = optarg;
            break;
        case OPT_MOTION:
            cfg.motion = true;
            break;
        case OPT_MIN_AREA:
            if (!parse_number(optarg ? optarg : "", cfg.min_area)) {
                error_msg = "Invalid --min-area value";
                return false;
            }
            break;
        case OPT_HUD:
            cfg.hud = true;
            break;
        case OPT_NO_HUD:
            cfg.hud = false;
            break;
        case OPT_GRID:
            cfg.grid = true;
            break;
        case OPT_CROSSHAIR:
            cfg.crosshair = true;
            break;
        case OPT_HISTOGRAM:
            cfg.histogram = true;
            break;
        case OPT_TITLE:
            cfg.title = optarg;
            break;
        case OPT_PREVIEW:
            cfg.preview = true;
            break;
        case OPT_FAKESINK:
            cfg.use_fakesink = true;
            cfg.headless = true;
            break;
        case OPT_HEADLESS:
            cfg.headless = true;
            break;
        case OPT_GUI_SMOKE:
            cfg.gui_smoke = true;
            break;
        case OPT_LIST_DEVICES:
            cfg.list_devices = true;
            break;
        default:
            error_msg = "Unknown or malformed command-line option";
            return false;
        }
    }

    if (cfg.width <= 0 || cfg.height <= 0 || cfg.fps <= 0) {
        error_msg = "--width, --height, and --fps must be positive integers";
        return false;
    }
    if (cfg.strength < 0.0 || cfg.strength > 1.0) {
        error_msg = "--strength must be in [0.0, 1.0]";
        return false;
    }
    if (cfg.split < 0.0 || cfg.split > 1.0) {
        error_msg = "--split must be in [0.0, 1.0]";
        return false;
    }

    static const std::set<std::string> valid_formats = {"YUY2", "I420", "NV12"};
    if (valid_formats.find(cfg.sink_format) == valid_formats.end()) {
        error_msg = "--sink-format must be one of: YUY2, I420, NV12";
        return false;
    }

    static const std::set<std::string> valid_kernels = {"sharpen", "edge",     "emboss",
                                                        "blur",    "identity", "none"};
    if (valid_kernels.find(cfg.kernel) == valid_kernels.end()) {
        error_msg = "--kernel must be one of: sharpen, edge, emboss, blur, identity, none";
        return false;
    }

    static const std::set<std::string> valid_colors = {"green", "red", "cyan", "yellow"};
    if (valid_colors.find(cfg.peaking_color) == valid_colors.end()) {
        error_msg = "--peaking-color must be one of: green, red, cyan, yellow";
        return false;
    }

    return true;
}

void print_help(const char* prog_name) {
    std::cout
        << "Usage: " << (prog_name ? prog_name : "cvcam") << " [OPTIONS]\n"
        << "\n"
        << "CV Virtual Cam Studio (Qt6/QML GUI by default, or headless GStreamer CLI)\n"
        << "\n"
        << "Modes:\n"
        << "  (default)                 Launch Qt6/QML Studio GUI\n"
        << "  --headless                Run pure GStreamer CLI pipeline without Qt GUI\n"
        << "  --gui-smoke               Run QML offscreen self-test and exit\n"
        << "  --list-devices            List accessible V4L2 devices and exit\n"
        << "  -h, --help                Show this help text and exit\n"
        << "\n"
        << "Source & Output Options:\n"
        << "  --input <dev>             Input V4L2 camera device (default: /dev/video0)\n"
        << "  --test-src <pattern>      Use videotestsrc pattern (e.g. ball, smpte)\n"
        << "  --width <px>              Frame width (default: 1280)\n"
        << "  --height <px>             Frame height (default: 720)\n"
        << "  --fps <rate>              Framerate (default: 30)\n"
        << "  --num-buffers <n>         Stop after N buffers (videotestsrc only)\n"
        << "  --output <dev>            Output V4L2 loopback device (default: /dev/video10)\n"
        << "  --sink-format <fmt>       Output pixel format: YUY2|I420|NV12 (default: YUY2)\n"
        << "  --fakesink                Use fakesink instead of v4l2sink (implies --headless)\n"
        << "  --preview                 Add local autovideosink tee branch in headless mode\n"
        << "\n"
        << "Filter Options (Headless Mode):\n"
        << "  --kernel <mode>           sharpen|edge|emboss|blur|identity|none (default: sharpen)\n"
        << "  --matrix <csv>            Custom 3x3 or 5x5 convolution matrix\n"
        << "  --strength <0.0..1.0>     Kernel blend strength (default: 1.0)\n"
        << "  --split <0.0..1.0>        Before/after split position (default: 0.0)\n"
        << "  --peaking                 Enable cvfocus peaking highlight\n"
        << "  --peaking-color <color>   green|red|cyan|yellow (default: green)\n"
        << "  --motion                  Enable cvmotion contour detector\n"
        << "  --min-area <px>           Minimum motion contour area (default: 500)\n"
        << "  --hud / --no-hud          Enable or disable cvoverlay HUD (default: enabled)\n"
        << "  --grid                    Enable rule-of-thirds grid overlay\n"
        << "  --crosshair               Enable center crosshair overlay\n"
        << "  --histogram               Enable live 32-bin RGB histogram\n"
        << "  --title <text>            Custom HUD title\n";
}

} // namespace cvcam
