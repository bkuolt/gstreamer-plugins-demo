#include "app/cli.hpp"
#include "common/cv_frame.hpp"
#include "common/cv_meta.hpp"
#include "common/gst_raii.hpp"
#include "common/kernel_parser.hpp"
#include "common/v4l2_controls.hpp"

#include <gst/gst.h>

#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            std::abort();                                                                          \
        }                                                                                          \
    } while (0)

namespace {

bool run_cli_case(const std::vector<std::string>& args, cvcam::AppConfig& cfg, std::string& err) {
    std::vector<char*> argv;
    argv.reserve(args.size());
    std::vector<std::string> mutable_args = args;
    for (auto& a : mutable_args) {
        argv.push_back(a.data());
    }
    return cvcam::parse_cli(static_cast<int>(argv.size()), argv.data(), cfg, err);
}

} // namespace

int main(int argc, char* argv[]) {
    gst_init(&argc, &argv);

    // 1. kernel_parser tests
    {
        const auto k3 = gstcv::parse_kernel_matrix("0,-1,0,-1,5,-1,0,-1,0");
        CHECK(k3.has_value());
        CHECK(k3->rows == 3 && k3->cols == 3);
        CHECK(std::fabs(k3->at<float>(1, 1) - 5.0F) < 1e-6F);

        const auto k5 =
            gstcv::parse_kernel_matrix("1 0 0 0 1; 0 1 0 1 0; 0 0 1 0 0; 0 1 0 1 0; 1 0 0 0 1");
        CHECK(k5.has_value());
        CHECK(k5->rows == 5 && k5->cols == 5);

        CHECK(!gstcv::parse_kernel_matrix("").has_value());
        CHECK(!gstcv::parse_kernel_matrix("1,2,3,4").has_value());
        CHECK(!gstcv::parse_kernel_matrix("1,2,3,4,5,6,7,8,9,10").has_value());
        CHECK(!gstcv::parse_kernel_matrix("0,0,0,0,abc,0,0,0,0").has_value());
        CHECK(!gstcv::parse_kernel_matrix("nan,0,0,0,0,0,0,0,0").has_value());
        CHECK(!gstcv::parse_kernel_matrix("inf,0,0,0,0,0,0,0,0").has_value());
    }

    // 2. Locale-independence test (LC_NUMERIC=de_DE.UTF-8 or C fallback)
    {
        const char* prev_loc = std::setlocale(LC_ALL, nullptr);
        const std::string saved_locale = prev_loc ? prev_loc : "C";
        if (!std::setlocale(LC_ALL, "de_DE.UTF-8")) {
            std::setlocale(LC_ALL, "C");
        }

        const auto kf = gstcv::parse_kernel_matrix("0.25,0.5,0.25,0.5,1.0,0.5,0.25,0.5,0.25");
        CHECK(kf.has_value());
        CHECK(std::fabs(kf->at<float>(0, 0) - 0.25F) < 1e-6F);
        CHECK(std::fabs(kf->at<float>(1, 1) - 1.0F) < 1e-6F);

        cvcam::AppConfig cfg;
        std::string err;
        CHECK(run_cli_case(
            {"cvcam", "--headless", "--fakesink", "--strength", "0.75", "--split", "0.5"}, cfg,
            err));
        CHECK(std::fabs(cfg.strength - 0.75) < 1e-9);
        CHECK(std::fabs(cfg.split - 0.5) < 1e-9);

        std::setlocale(LC_ALL, saved_locale.c_str());
    }

    // 3. cvcam::parse_cli unit tests
    {
        cvcam::AppConfig cfg;
        std::string err;
        CHECK(run_cli_case({"cvcam",         "--headless",  "--test-src", "ball",     "--width",
                            "640",           "--height",    "480",        "--fps",    "60",
                            "--num-buffers", "20",          "--fakesink", "--kernel", "edge",
                            "--peaking",     "--motion",    "--min-area", "250",      "--no-hud",
                            "--grid",        "--crosshair", "--histogram"},
                           cfg, err));
        CHECK(cfg.headless);
        CHECK(cfg.use_fakesink);
        CHECK(cfg.test_pattern == "ball");
        CHECK(cfg.width == 640 && cfg.height == 480 && cfg.fps == 60);
        CHECK(cfg.num_buffers == 20);
        CHECK(cfg.kernel == "edge");
        CHECK(cfg.peaking && cfg.motion && !cfg.hud);
        CHECK(cfg.grid && cfg.crosshair && cfg.histogram);
        CHECK(cfg.min_area == 250U);

        // Invalid range & malformed numbers
        cvcam::AppConfig bad_cfg;
        CHECK(!run_cli_case({"cvcam", "--width", "0"}, bad_cfg, err));
        CHECK(!run_cli_case({"cvcam", "--strength", "1.5"}, bad_cfg, err));
        CHECK(!run_cli_case({"cvcam", "--split", "-0.1"}, bad_cfg, err));
        CHECK(!run_cli_case({"cvcam", "--min-area", "-5"}, bad_cfg, err));
        CHECK(!run_cli_case({"cvcam", "--sink-format", "BGR"}, bad_cfg, err));
        CHECK(!run_cli_case({"cvcam", "--kernel", "bogus"}, bad_cfg, err));
        CHECK(!run_cli_case({"cvcam", "--strength", "nan"}, bad_cfg, err));
    }

    // 4. gstcv::GstPtr, CapsPtr, BufferPtr & ObjectLock RAII tests
    {
        gstcv::GstPtr<GstElement> pipeline(gst_pipeline_new("raii-test-pipeline"));
        CHECK(pipeline != nullptr);
        {
            const gstcv::ObjectLock lock(pipeline.get());
            CHECK(GST_IS_PIPELINE(pipeline.get()));
        }

        gstcv::CapsPtr caps(gst_caps_from_string("video/x-raw,format=BGR,width=64,height=64"));
        CHECK(caps != nullptr);
        CHECK(gst_caps_is_fixed(caps.get()));

        gstcv::BufferPtr buf(gst_buffer_new_allocate(nullptr, 32, nullptr));
        CHECK(buf != nullptr);
        CHECK(gst_buffer_get_size(buf.get()) == 32);
    }

    // 5. GstCvAnalysisMeta attach & copy transform tests
    {
        gstcv::BufferPtr buf(gst_buffer_new_allocate(nullptr, 64, nullptr));
        CHECK(buf != nullptr);
        CHECK(gst_buffer_get_cv_analysis_meta(buf.get()) == nullptr);

        GstCvAnalysisMeta* meta = gst_buffer_get_or_add_cv_analysis_meta(buf.get());
        CHECK(meta != nullptr);
        CHECK(meta->has_focus_metrics == FALSE);
        CHECK(meta->num_boxes == 0);

        meta->has_focus_metrics = TRUE;
        meta->sharpness_score = 314.15;
        meta->mean_luma = 128.5;
        meta->has_motion_boxes = TRUE;
        meta->num_boxes = 1;
        meta->boxes[0].x = 12;
        meta->boxes[0].y = 24;
        meta->boxes[0].width = 40;
        meta->boxes[0].height = 50;
        meta->boxes[0].area = 2000;
        std::snprintf(meta->boxes[0].label, GST_CV_BOX_LABEL_LEN, "motion#1");

        gstcv::BufferPtr copy(gst_buffer_copy_deep(buf.get()));
        CHECK(copy != nullptr);
        const GstCvAnalysisMeta* copied_meta = gst_buffer_get_cv_analysis_meta(copy.get());
        CHECK(copied_meta != nullptr);
        CHECK(copied_meta->has_focus_metrics == TRUE);
        CHECK(std::fabs(copied_meta->sharpness_score - 314.15) < 1e-6);
        CHECK(copied_meta->has_motion_boxes == TRUE);
        CHECK(copied_meta->num_boxes == 1);
        CHECK(copied_meta->boxes[0].x == 12);
        CHECK(std::strcmp(copied_meta->boxes[0].label, "motion#1") == 0);
    }

    // 6. BGR vs RGB color scalar ordering & format_name string_view
    {
        const cv::Scalar bgr = gstcv::make_color_scalar(GST_VIDEO_FORMAT_BGR, 255, 10, 20);
        CHECK(bgr[0] == 20 && bgr[1] == 10 && bgr[2] == 255);

        const cv::Scalar rgb = gstcv::make_color_scalar(GST_VIDEO_FORMAT_RGB, 255, 10, 20);
        CHECK(rgb[0] == 255 && rgb[1] == 10 && rgb[2] == 20);

        CHECK(gstcv::format_name(GST_VIDEO_FORMAT_BGR) == "BGR");
        CHECK(gstcv::format_name(GST_VIDEO_FORMAT_UNKNOWN) == "UNKNOWN");
    }

    // 7. V4L2 missing device handling
    {
        const auto snap = gstcv::read_v4l2_controls("/dev/nonexistent_video_device_99");
        CHECK(!snap.device_accessible);
    }

    gst_deinit();
    return 0;
}
