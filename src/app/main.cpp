#include "app/cli.hpp"
#include "app/pipeline_builder.hpp"
#include "common/gst_raii.hpp"
#include "common/v4l2_controls.hpp"

#ifdef CVCAM_WITH_GUI
#include "app/cv_cam_controller.hpp"
#include "app/video_surface.hpp"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QTimer>
#include <QUrl>
#endif

#include <glib-unix.h>
#include <gst/gst.h>

#include <csignal>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

void scan_local_plugins() {
    std::error_code ec;
    const auto exe_path = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (ec) {
        return;
    }
    const auto plugins_dir = exe_path.parent_path() / "plugins";
    if (std::filesystem::is_directory(plugins_dir, ec)) {
        gst_registry_scan_path(gst_registry_get(), plugins_dir.c_str());
    }
}

struct HeadlessLoopCtx {
    GMainLoop* loop = nullptr;
    int exit_code = 0;
};

gboolean on_unix_signal(gpointer user_data) {
    auto* ctx = static_cast<HeadlessLoopCtx*>(user_data);
    if (ctx && ctx->loop) {
        g_main_loop_quit(ctx->loop);
    }
    return G_SOURCE_REMOVE;
}

gboolean on_bus_message(GstBus* /*bus*/, GstMessage* msg, gpointer user_data) {
    auto* ctx = static_cast<HeadlessLoopCtx*>(user_data);
    switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
        GError* raw_err = nullptr;
        gchar* raw_dbg = nullptr;
        gst_message_parse_error(msg, &raw_err, &raw_dbg);
        gstcv::ErrorPtr err(raw_err);
        gstcv::GlibStrPtr dbg(raw_dbg);
        std::cerr << "GStreamer error: " << (err ? err->message : "unknown") << "\n";
        if (dbg && *dbg.get() != '\0') {
            std::cerr << "Debug info: " << dbg.get() << "\n";
        }
        ctx->exit_code = 1;
        g_main_loop_quit(ctx->loop);
        break;
    }
    case GST_MESSAGE_EOS:
        g_main_loop_quit(ctx->loop);
        break;
    default:
        break;
    }
    return TRUE;
}

int run_headless(const cvcam::AppConfig& cfg) {
    std::string error_msg;
    gstcv::GstPtr<GstElement> pipeline = cvcam::build_pipeline(cfg, error_msg);
    if (!pipeline) {
        std::cerr << "Error: " << error_msg << "\n";
        return 1;
    }

    gstcv::MainLoopPtr loop(g_main_loop_new(nullptr, FALSE));
    HeadlessLoopCtx ctx{loop.get(), 0};

    guint bus_watch_id = 0;
    {
        gstcv::GstPtr<GstBus> bus(gst_element_get_bus(pipeline.get()));
        bus_watch_id = gst_bus_add_watch(bus.get(), on_bus_message, &ctx);
    }

    const guint sigint_id = g_unix_signal_add(SIGINT, on_unix_signal, &ctx);
    const guint sigterm_id = g_unix_signal_add(SIGTERM, on_unix_signal, &ctx);

    const GstStateChangeReturn ret = gst_element_set_state(pipeline.get(), GST_STATE_PLAYING);
    if (ret == GST_STATE_CHANGE_FAILURE) {
        std::cerr << "Error: Failed to start GStreamer pipeline\n";
        ctx.exit_code = 1;
    } else {
        g_main_loop_run(loop.get());
    }

    g_source_remove(sigint_id);
    g_source_remove(sigterm_id);
    g_source_remove(bus_watch_id);

    gst_element_set_state(pipeline.get(), GST_STATE_NULL);
    return ctx.exit_code;
}

} // namespace

int main(int argc, char* argv[]) {
    gst_init(&argc, &argv);
    scan_local_plugins();

    cvcam::AppConfig cfg;
    std::string error_msg;
    if (!cvcam::parse_cli(argc, argv, cfg, error_msg)) {
        std::cerr << "Error: " << error_msg << "\n";
        cvcam::print_help(argv[0]);
        return 1;
    }

    if (cfg.show_help) {
        cvcam::print_help(argv[0]);
        return 0;
    }

    if (cfg.list_devices) {
        const auto devices = gstcv::list_v4l2_devices();
        if (devices.empty()) {
            std::cout << "No accessible V4L2 devices found.\n";
        } else {
            for (const auto& d : devices) {
                std::cout << d.path << "  [" << d.card_name << "]  driver=" << d.driver_name
                          << "  capture=" << (d.is_capture ? "yes" : "no")
                          << "  output=" << (d.is_output ? "yes" : "no") << "\n";
            }
        }
        return 0;
    }

    if (cfg.headless || cfg.use_fakesink) {
        return run_headless(cfg);
    }

#ifdef CVCAM_WITH_GUI
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    cvcam::CvCamController controller;
    QObject::connect(&app, &QGuiApplication::aboutToQuit, &controller,
                     &cvcam::CvCamController::stop);

    qmlRegisterType<cvcam::VideoSurfaceItem>("CvCam", 1, 0, "VideoSurface");
    qmlRegisterSingletonInstance("CvCam", 1, 0, "CvCamController", &controller);

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        []() { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/CvCam/qml/Main.qml")));

    if (cfg.gui_smoke) {
        QTimer::singleShot(150, &controller, [&]() {
            controller.setSelectedInputDevice(QStringLiteral("test:ball"));
            controller.setV4l2OutputEnabled(false);
            if (!controller.start()) {
                std::cerr << "GUI smoke test failed: controller.start() returned false: "
                          << controller.lastError().toStdString() << "\n";
                QCoreApplication::exit(1);
                return;
            }
            QTimer::singleShot(500, &controller, [&]() {
                if (!controller.running()) {
                    std::cerr << "GUI smoke test failed: controller not running\n";
                    QCoreApplication::exit(1);
                    return;
                }
                controller.stop();
                app.quit();
            });
        });
    }

    return app.exec();
#else
    std::cerr << "Error: cvcam was built with BUILD_GUI=OFF; pass --headless or --fakesink.\n";
    return 1;
#endif
}
