#include "app/cv_cam_controller.hpp"

#include "app/gst_pipeline_helpers.hpp"
#include "app/video_surface.hpp"
#include "common/v4l2_controls.hpp"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <gst/app/gstappsink.h>
#include <gst/video/video.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace cvcam {

CvCamController::CvCamController(QObject* parent) : QObject(parent) {
    m_busTimer.setInterval(100);
    connect(&m_busTimer, &QTimer::timeout, this, &CvCamController::pollBus);

    refreshDevices();
    discoverLocalPlugins();
    rebuildPluginListFromRegistry();
}

CvCamController::~CvCamController() {
    stop();
}

QString CvCamController::modprobeCommand() const {
    return QStringLiteral(
        "sudo modprobe v4l2loopback video_nr=10 card_label=\"CV Virtual Camera\" exclusive_caps=1");
}

bool CvCamController::isCoreFactory(const QString& factoryName) {
    return factoryName == QLatin1String("cvkernel") || factoryName == QLatin1String("cvfocus") ||
           factoryName == QLatin1String("cvmotion") || factoryName == QLatin1String("cvoverlay");
}

QString CvCamController::classifyCategory(const QString& factoryName, const QString& klass) {
    if (isCoreFactory(factoryName)) {
        return QStringLiteral("Core");
    }
    if (klass.contains(QLatin1String("Studio"), Qt::CaseInsensitive)) {
        return QStringLiteral("Studio");
    }
    if (klass.contains(QLatin1String("Optics"), Qt::CaseInsensitive)) {
        return QStringLiteral("Optics");
    }
    if (klass.contains(QLatin1String("Telemetry"), Qt::CaseInsensitive)) {
        return QStringLiteral("Telemetry");
    }
    if (klass.contains(QLatin1String("/FX"), Qt::CaseInsensitive)) {
        return QStringLiteral("FX");
    }
    return QStringLiteral("External");
}

QVariantList CvCamController::availablePlugins() const {
    QVariantList list;
    list.reserve(m_plugins.size());
    for (const auto& entry : m_plugins) {
        QVariantMap map;
        map.insert(QStringLiteral("factoryName"), entry.factoryName);
        map.insert(QStringLiteral("pluginName"), entry.pluginName);
        map.insert(QStringLiteral("category"), entry.category);
        map.insert(QStringLiteral("longName"), entry.longName);
        map.insert(QStringLiteral("description"), entry.description);
        map.insert(QStringLiteral("enabled"), entry.enabled);
        map.insert(QStringLiteral("expanded"), entry.expanded);
        list.append(map);
    }
    return list;
}

int CvCamController::activePluginCount() const {
    int count = 0;
    for (const auto& entry : m_plugins) {
        if (entry.enabled) {
            ++count;
        }
    }
    return count;
}

void CvCamController::setSelectedInputDevice(const QString& device) {
    if (m_selectedInputDevice == device) {
        return;
    }
    m_selectedInputDevice = device;
    emit configChanged();
}

void CvCamController::setOutputDevice(const QString& device) {
    if (m_outputDevice == device) {
        return;
    }
    m_outputDevice = device;
    updateV4l2OutputReady();
    emit configChanged();
    emit devicesChanged();
}

void CvCamController::setSinkFormat(const QString& format) {
    if (m_sinkFormat == format) {
        return;
    }
    m_sinkFormat = format;
    emit configChanged();
}

void CvCamController::setResolutionPreset(const QString& preset) {
    if (m_resolutionPreset == preset) {
        return;
    }
    m_resolutionPreset = preset;
    emit configChanged();
}

void CvCamController::setV4l2OutputEnabled(bool enabled) {
    if (m_v4l2OutputEnabled == enabled) {
        return;
    }
    m_v4l2OutputEnabled = enabled;
    emit configChanged();
}

void CvCamController::setVideoSurface(QObject* surface) {
    QMutexLocker lock(&m_surfaceMutex);
    m_surface = qobject_cast<VideoSurfaceItem*>(surface);
}

void CvCamController::updateV4l2OutputReady() {
    std::string ignored_err;
    m_v4l2OutputReady = check_v4l2_output_ready(m_outputDevice.toStdString(), ignored_err);
}

void CvCamController::refreshDevices() {
    QVariantList list;
    const auto devices = gstcv::list_v4l2_devices();
    QString firstRealCapture;

    for (const auto& d : devices) {
        if (!d.is_capture) {
            continue;
        }
        const QString path = QString::fromStdString(d.path);
        const QString card = QString::fromStdString(d.card_name);
        if (firstRealCapture.isEmpty()) {
            firstRealCapture = path;
        }
        QVariantMap item;
        item.insert(QStringLiteral("path"), path);
        item.insert(QStringLiteral("label"),
                    card + QStringLiteral(" (") + path + QStringLiteral(")"));
        list.append(item);
    }

    {
        QVariantMap ball;
        ball.insert(QStringLiteral("path"), QStringLiteral("test:ball"));
        ball.insert(QStringLiteral("label"), QStringLiteral("Test Pattern: Moving Ball"));
        list.append(ball);
    }
    {
        QVariantMap smpte;
        smpte.insert(QStringLiteral("path"), QStringLiteral("test:smpte"));
        smpte.insert(QStringLiteral("label"), QStringLiteral("Test Pattern: SMPTE Bars"));
        list.append(smpte);
    }

    m_inputDevices = list;
    if (!m_initialDeviceScanDone) {
        m_initialDeviceScanDone = true;
        if (m_selectedInputDevice == QLatin1String("test:ball") && !firstRealCapture.isEmpty()) {
            m_selectedInputDevice = firstRealCapture;
            emit configChanged();
        }
    }

    updateV4l2OutputReady();
    emit devicesChanged();
}

void CvCamController::discoverLocalPlugins() {
    GstRegistry* registry = gst_registry_get();
    if (!registry) {
        return;
    }

    std::error_code ec;
    const auto exe_path = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec) {
        const auto plugins_dir = exe_path.parent_path() / "plugins";
        if (std::filesystem::is_directory(plugins_dir, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(plugins_dir, ec)) {
                if (!entry.is_regular_file(ec) || entry.path().extension() != ".so") {
                    continue;
                }
                const std::string so_path = entry.path().string();
                gstcv::GstPtr<GstPlugin> plugin(gst_registry_lookup(registry, so_path.c_str()));
                if (!plugin) {
                    GError* raw_err = nullptr;
                    plugin.reset(gst_plugin_load_file(so_path.c_str(), &raw_err));
                    gstcv::ErrorPtr err(raw_err);
                }
                if (plugin) {
                    const QString pluginName = QString::fromUtf8(gst_plugin_get_name(plugin.get()));
                    m_bundledPluginNames.insert(pluginName);
                    if (!m_trackedPluginNames.contains(pluginName)) {
                        m_trackedPluginNames.append(pluginName);
                    }
                }
            }
        }
    }

    if (m_trackedPluginNames.isEmpty()) {
        if (gstcv::GstPtr<GstPlugin> fallback(gst_registry_find_plugin(registry, "cv")); fallback) {
            const QString pluginName = QString::fromUtf8(gst_plugin_get_name(fallback.get()));
            m_bundledPluginNames.insert(pluginName);
            m_trackedPluginNames.append(pluginName);
        }
    }
}

bool CvCamController::loadPluginFile(const QString& pathOrUrl) {
    QString localPath = pathOrUrl;
    const QUrl url(pathOrUrl);
    if (url.isLocalFile()) {
        localPath = url.toLocalFile();
    }
    if (localPath.isEmpty()) {
        return false;
    }

    GError* raw_err = nullptr;
    gstcv::GstPtr<GstPlugin> plugin(gst_plugin_load_file(localPath.toUtf8().constData(), &raw_err));
    gstcv::ErrorPtr err(raw_err);
    if (!plugin) {
        const QString msg =
            err ? QString::fromUtf8(err->message) : QStringLiteral("Failed to load plugin file");
        setError(msg);
        return false;
    }

    const QString pluginName = QString::fromUtf8(gst_plugin_get_name(plugin.get()));
    if (!m_trackedPluginNames.contains(pluginName)) {
        m_trackedPluginNames.append(pluginName);
    }
    clearError();
    rebuildPluginListFromRegistry();
    emit pluginsChanged();
    return true;
}

void CvCamController::rebuildPluginListFromRegistry() {
    GstRegistry* registry = gst_registry_get();
    if (!registry) {
        return;
    }

    QMap<QString, PluginEntry> existingByName;
    QStringList orderedExisting;
    for (const auto& entry : m_plugins) {
        existingByName.insert(entry.factoryName, entry);
        orderedExisting.append(entry.factoryName);
    }

    QMap<QString, PluginEntry> discovered;
    QStringList discoveryOrder;

    for (const QString& pluginName : m_trackedPluginNames) {
        GList* features =
            gst_registry_get_feature_list_by_plugin(registry, pluginName.toUtf8().constData());
        for (GList* it = features; it != nullptr; it = it->next) {
            auto* feat = GST_PLUGIN_FEATURE(it->data);
            if (!GST_IS_ELEMENT_FACTORY(feat)) {
                continue;
            }
            auto* factory = GST_ELEMENT_FACTORY(feat);
            const char* klass_c =
                gst_element_factory_get_metadata(factory, GST_ELEMENT_METADATA_KLASS);
            const QString klass = klass_c ? QString::fromUtf8(klass_c) : QString();
            if (!klass.contains(QLatin1String("Video"), Qt::CaseInsensitive) &&
                !klass.contains(QLatin1String("Filter"), Qt::CaseInsensitive) &&
                !klass.contains(QLatin1String("Effect"), Qt::CaseInsensitive)) {
                continue;
            }

            // Only linear 1-in-1-out BGR-capable video filters belong in cvcam's filter chain.
            {
                const GList* pads = gst_element_factory_get_static_pad_templates(factory);
                gstcv::CapsPtr bgr_caps(gst_caps_from_string("video/x-raw,format=BGR"));
                int always_sink = 0;
                int always_src = 0;
                int other_pads = 0;
                bool sink_bgr_ok = false;
                bool src_bgr_ok = false;
                for (const GList* p = pads; p != nullptr; p = p->next) {
                    const auto* tmpl = static_cast<const GstStaticPadTemplate*>(p->data);
                    if (tmpl->presence != GST_PAD_ALWAYS) {
                        ++other_pads;
                        continue;
                    }
                    gstcv::CapsPtr tcaps(
                        gst_static_pad_template_get_caps(const_cast<GstStaticPadTemplate*>(tmpl)));
                    const bool ok =
                        (tcaps && bgr_caps && gst_caps_can_intersect(tcaps.get(), bgr_caps.get()));
                    if (tmpl->direction == GST_PAD_SINK) {
                        ++always_sink;
                        sink_bgr_ok = sink_bgr_ok || ok;
                    } else if (tmpl->direction == GST_PAD_SRC) {
                        ++always_src;
                        src_bgr_ok = src_bgr_ok || ok;
                    }
                }
                if (always_sink != 1 || always_src != 1 || other_pads != 0 || !sink_bgr_ok ||
                    !src_bgr_ok) {
                    continue;
                }
            }

            // Only linear 1-in-1-out BGR-capable video filters belong in cvcam's filter chain.
            {
                const GList* pads = gst_element_factory_get_static_pad_templates(factory);
                gstcv::CapsPtr bgr_caps(gst_caps_from_string("video/x-raw,format=BGR"));
                int always_sink = 0;
                int always_src = 0;
                int other_pads = 0;
                bool sink_bgr_ok = false;
                bool src_bgr_ok = false;
                for (const GList* p = pads; p != nullptr; p = p->next) {
                    const auto* tmpl = static_cast<const GstStaticPadTemplate*>(p->data);
                    if (tmpl->presence != GST_PAD_ALWAYS) {
                        ++other_pads;
                        continue;
                    }
                    gstcv::CapsPtr tcaps(
                        gst_static_pad_template_get_caps(const_cast<GstStaticPadTemplate*>(tmpl)));
                    const bool ok =
                        (tcaps && bgr_caps && gst_caps_can_intersect(tcaps.get(), bgr_caps.get()));
                    if (tmpl->direction == GST_PAD_SINK) {
                        ++always_sink;
                        sink_bgr_ok = sink_bgr_ok || ok;
                    } else if (tmpl->direction == GST_PAD_SRC) {
                        ++always_src;
                        src_bgr_ok = src_bgr_ok || ok;
                    }
                }
                if (always_sink != 1 || always_src != 1 || other_pads != 0 || !sink_bgr_ok ||
                    !src_bgr_ok) {
                    continue;
                }
            }

            const QString factoryName = QString::fromUtf8(gst_plugin_feature_get_name(feat));
            if (discovered.contains(factoryName)) {
                continue;
            }

            const char* longName_c =
                gst_element_factory_get_metadata(factory, GST_ELEMENT_METADATA_LONGNAME);
            const char* desc_c =
                gst_element_factory_get_metadata(factory, GST_ELEMENT_METADATA_DESCRIPTION);

            PluginEntry entry;
            entry.factoryName = factoryName;
            entry.pluginName = pluginName;
            entry.category = classifyCategory(factoryName, klass);
            entry.longName = longName_c ? QString::fromUtf8(longName_c) : factoryName;
            entry.description = desc_c ? QString::fromUtf8(desc_c) : QString();

            if (existingByName.contains(factoryName)) {
                entry.enabled = existingByName[factoryName].enabled;
                entry.expanded = existingByName[factoryName].expanded;
            } else {
                const bool isBundled = m_bundledPluginNames.contains(pluginName);
                entry.enabled = isCoreFactory(factoryName) || !isBundled;
                entry.expanded = false;
            }

            discovered.insert(factoryName, entry);
            discoveryOrder.append(factoryName);
        }
        gst_plugin_feature_list_free(features);
    }

    QList<PluginEntry> rebuilt;
    QSet<QString> added;
    for (const QString& name : orderedExisting) {
        if (discovered.contains(name) && !added.contains(name)) {
            rebuilt.append(discovered.value(name));
            added.insert(name);
        }
    }
    for (const QString& name : discoveryOrder) {
        if (!added.contains(name)) {
            rebuilt.append(discovered.value(name));
            added.insert(name);
        }
    }

    m_plugins = rebuilt;
}

void CvCamController::setPluginEnabled(const QString& factoryName, bool enabled) {
    bool changed = false;
    for (auto& entry : m_plugins) {
        if (entry.factoryName == factoryName) {
            if (entry.enabled != enabled) {
                entry.enabled = enabled;
                changed = true;
            }
            break;
        }
    }
    if (!changed) {
        return;
    }
    m_activePreset = QStringLiteral("custom");
    emit pluginsChanged();
    if (m_running) {
        restart();
    }
}

void CvCamController::setPluginExpanded(const QString& factoryName, bool expanded) {
    for (auto& entry : m_plugins) {
        if (entry.factoryName == factoryName) {
            if (entry.expanded != expanded) {
                entry.expanded = expanded;
                emit pluginsChanged();
            }
            return;
        }
    }
}

void CvCamController::disableAllFancyPlugins() {
    bool changed = false;
    for (auto& entry : m_plugins) {
        if (m_bundledPluginNames.contains(entry.pluginName) && !isCoreFactory(entry.factoryName)) {
            if (entry.enabled) {
                entry.enabled = false;
                changed = true;
            }
        }
    }
    if (!changed) {
        return;
    }
    m_activePreset = QStringLiteral("custom");
    emit pluginsChanged();
    if (m_running) {
        restart();
    }
}

void CvCamController::disableAllPlugins() {
    bool changed = false;
    for (auto& entry : m_plugins) {
        if (entry.enabled) {
            entry.enabled = false;
            changed = true;
        }
    }
    m_activePreset = QStringLiteral("clean");
    if (!changed) {
        emit pluginsChanged();
        return;
    }
    emit pluginsChanged();
    if (m_running) {
        restart();
    }
}

void CvCamController::reorderEnabledFront(const QStringList& orderedFactories) {
    QList<PluginEntry> front;
    QList<PluginEntry> rest;
    QMap<QString, PluginEntry> byName;
    for (const auto& entry : m_plugins) {
        byName.insert(entry.factoryName, entry);
    }

    QSet<QString> placed;
    for (const QString& name : orderedFactories) {
        if (byName.contains(name) && !placed.contains(name)) {
            front.append(byName.value(name));
            placed.insert(name);
        }
    }
    for (const auto& entry : m_plugins) {
        if (!placed.contains(entry.factoryName)) {
            rest.append(entry);
        }
    }
    front.append(rest);
    m_plugins = front;
}

void CvCamController::applyPreset(const QString& presetId) {
    for (auto& entry : m_plugins) {
        entry.enabled = false;
    }

    auto enableWith = [&](const QString& factory, const QVariantMap& props) {
        for (auto& entry : m_plugins) {
            if (entry.factoryName == factory) {
                entry.enabled = true;
                break;
            }
        }
        m_pluginProps[factory] = props;
    };

    QStringList order;
    if (presetId == QLatin1String("clean")) {
        // Pure raw camera pass-through
    } else if (presetId == QLatin1String("broadcast")) {
        order = {
            QStringLiteral("cvrelight"),
            QStringLiteral("cvbeauty"),
            QStringLiteral("cvkernel"),
        };
        enableWith(QStringLiteral("cvrelight"), {{QStringLiteral("clip-limit"), 1.8},
                                                 {QStringLiteral("warmth"), 5.0},
                                                 {QStringLiteral("vignette"), 0.18}});
        enableWith(QStringLiteral("cvbeauty"), {{QStringLiteral("smooth"), 0.35},
                                                {QStringLiteral("detail"), 0.25},
                                                {QStringLiteral("saturation"), 1.08}});
        enableWith(QStringLiteral("cvkernel"),
                   {{QStringLiteral("kernel"), QStringLiteral("sharpen")},
                    {QStringLiteral("strength"), 0.35},
                    {QStringLiteral("split"), 0.0}});
    } else if (presetId == QLatin1String("privacy")) {
        order = {
            QStringLiteral("cvmotion"),
            QStringLiteral("cvprivacy"),
            QStringLiteral("cvrelight"),
        };
        enableWith(QStringLiteral("cvmotion"),
                   {{QStringLiteral("enabled"), true}, {QStringLiteral("min-area"), 300}});
        enableWith(QStringLiteral("cvprivacy"), {{QStringLiteral("mode"), QStringLiteral("border")},
                                                 {QStringLiteral("blur-strength"), 45}});
        enableWith(QStringLiteral("cvrelight"), {{QStringLiteral("clip-limit"), 2.0},
                                                 {QStringLiteral("warmth"), 4.0},
                                                 {QStringLiteral("vignette"), 0.22}});
    } else if (presetId == QLatin1String("cinema")) {
        order = {
            QStringLiteral("cvlut"),
            QStringLiteral("cvtiltshift"),
            QStringLiteral("cvrelight"),
        };
        enableWith(QStringLiteral("cvlut"),
                   {{QStringLiteral("preset"), QStringLiteral("teal-orange")},
                    {QStringLiteral("strength"), 0.85},
                    {QStringLiteral("contrast"), 1.12},
                    {QStringLiteral("gamma"), 0.98}});
        enableWith(QStringLiteral("cvtiltshift"), {{QStringLiteral("band"), 0.30},
                                                   {QStringLiteral("blur-size"), 15},
                                                   {QStringLiteral("saturation"), 1.18}});
        enableWith(QStringLiteral("cvrelight"), {{QStringLiteral("clip-limit"), 1.5},
                                                 {QStringLiteral("warmth"), 2.0},
                                                 {QStringLiteral("vignette"), 0.30}});
    } else if (presetId == QLatin1String("cyberpunk")) {
        order = {
            QStringLiteral("cvneon"),
            QStringLiteral("cvglitch"),
        };
        enableWith(QStringLiteral("cvneon"), {{QStringLiteral("color"), QStringLiteral("cyan")},
                                              {QStringLiteral("glow"), 13},
                                              {QStringLiteral("bg-dim"), 0.35}});
        enableWith(QStringLiteral("cvglitch"), {{QStringLiteral("chroma-shift"), 6},
                                                {QStringLiteral("slice-intensity"), 0.25},
                                                {QStringLiteral("scanlines"), true}});
    } else if (presetId == QLatin1String("telemetry")) {
        order = {
            QStringLiteral("cvfocus"),
            QStringLiteral("cvmotion"),
            QStringLiteral("cvoverlay"),
            QStringLiteral("cvscope"),
        };
        enableWith(QStringLiteral("cvfocus"),
                   {{QStringLiteral("peaking"), true},
                    {QStringLiteral("peaking-color"), QStringLiteral("cyan")}});
        enableWith(QStringLiteral("cvmotion"),
                   {{QStringLiteral("enabled"), true}, {QStringLiteral("min-area"), 150}});
        enableWith(QStringLiteral("cvoverlay"), {{QStringLiteral("hud"), true},
                                                 {QStringLiteral("grid"), true},
                                                 {QStringLiteral("crosshair"), true},
                                                 {QStringLiteral("histogram"), true},
                                                 {QStringLiteral("draw-meta"), true}});
        enableWith(QStringLiteral("cvscope"), {{QStringLiteral("mode"), QStringLiteral("both")},
                                               {QStringLiteral("opacity"), 0.75},
                                               {QStringLiteral("full-screen"), false}});
    }

    if (!order.isEmpty()) {
        reorderEnabledFront(order);
    }
    m_activePreset = presetId;
    emit pluginsChanged();
    if (m_running) {
        restart();
    }
}

void CvCamController::resetPluginProperties(const QString& factoryName) {
    m_pluginProps.remove(factoryName);

    if (GstElement* live = m_liveElements.value(factoryName, nullptr)) {
        guint n_props = 0;
        GParamSpec** specs = g_object_class_list_properties(G_OBJECT_GET_CLASS(live), &n_props);
        for (guint i = 0; i < n_props; ++i) {
            GParamSpec* pspec = specs[i];
            if ((pspec->flags & G_PARAM_READWRITE) != G_PARAM_READWRITE) {
                continue;
            }
            const QString name = QString::fromUtf8(pspec->name);
            if (name == QLatin1String("name") || name == QLatin1String("parent") ||
                name == QLatin1String("qos")) {
                continue;
            }
            GValue def_val = G_VALUE_INIT;
            g_value_init(&def_val, G_PARAM_SPEC_VALUE_TYPE(pspec));
            g_param_value_set_default(pspec, &def_val);
            g_object_set_property(G_OBJECT(live), pspec->name, &def_val);
            g_value_unset(&def_val);
        }
        g_free(static_cast<gpointer>(specs));
    }

    m_activePreset = QStringLiteral("custom");
    emit pluginsChanged();
}

void CvCamController::movePlugin(const QString& factoryName, int delta) {
    int idx = -1;
    for (int i = 0; i < m_plugins.size(); ++i) {
        if (m_plugins[i].factoryName == factoryName) {
            idx = i;
            break;
        }
    }
    const int target = idx + delta;
    if (idx < 0 || target < 0 || target >= m_plugins.size() || idx == target) {
        return;
    }
    m_plugins.swapItemsAt(idx, target);
    m_activePreset = QStringLiteral("custom");
    emit pluginsChanged();
    if (m_running) {
        restart();
    }
}

QVariantList CvCamController::inspectElementProperties(const QString& factoryName) const {
    QVariantList result;
    gstcv::GstPtr<GstElementFactory> factory(
        gst_element_factory_find(factoryName.toUtf8().constData()));
    if (!factory) {
        return result;
    }

    gstcv::GstPtr<GstElement> tmp(gst_element_factory_create(factory.get(), nullptr));
    if (!tmp) {
        return result;
    }

    const QVariantMap saved = m_pluginProps.value(factoryName);

    guint n_props = 0;
    GParamSpec** specs = g_object_class_list_properties(G_OBJECT_GET_CLASS(tmp.get()), &n_props);
    for (guint i = 0; i < n_props; ++i) {
        GParamSpec* pspec = specs[i];
        const QString name = QString::fromUtf8(pspec->name);
        if (name == QLatin1String("name") || name == QLatin1String("parent") ||
            name == QLatin1String("qos")) {
            continue;
        }
        if ((pspec->flags & G_PARAM_READABLE) == 0 || (pspec->flags & G_PARAM_WRITABLE) == 0) {
            continue;
        }

        const GType vtype = G_PARAM_SPEC_VALUE_TYPE(pspec);
        GValue gval = G_VALUE_INIT;
        g_value_init(&gval, vtype);
        g_object_get_property(G_OBJECT(tmp.get()), pspec->name, &gval);

        QVariantMap item;
        item.insert(QStringLiteral("name"), name);
        const char* blurb = g_param_spec_get_blurb(pspec);
        item.insert(QStringLiteral("blurb"), QString::fromUtf8(blurb ? blurb : ""));

        bool supported = true;
        if (vtype == G_TYPE_BOOLEAN) {
            item.insert(QStringLiteral("type"), QStringLiteral("bool"));
            item.insert(QStringLiteral("value"), static_cast<bool>(g_value_get_boolean(&gval)));
        } else if (vtype == G_TYPE_INT) {
            auto* sp = G_PARAM_SPEC_INT(pspec);
            item.insert(QStringLiteral("type"), QStringLiteral("int"));
            item.insert(QStringLiteral("min"), sp->minimum);
            item.insert(QStringLiteral("max"), sp->maximum);
            item.insert(QStringLiteral("value"), g_value_get_int(&gval));
        } else if (vtype == G_TYPE_UINT) {
            auto* sp = G_PARAM_SPEC_UINT(pspec);
            item.insert(QStringLiteral("type"), QStringLiteral("int"));
            item.insert(QStringLiteral("min"), static_cast<int>(sp->minimum));
            item.insert(QStringLiteral("max"),
                        static_cast<int>(std::min<guint>(sp->maximum, 100000)));
            item.insert(QStringLiteral("value"), static_cast<int>(g_value_get_uint(&gval)));
        } else if (vtype == G_TYPE_DOUBLE) {
            auto* sp = G_PARAM_SPEC_DOUBLE(pspec);
            item.insert(QStringLiteral("type"), QStringLiteral("double"));
            item.insert(QStringLiteral("min"), sp->minimum);
            item.insert(QStringLiteral("max"), sp->maximum);
            item.insert(QStringLiteral("value"), g_value_get_double(&gval));
        } else if (vtype == G_TYPE_FLOAT) {
            auto* sp = G_PARAM_SPEC_FLOAT(pspec);
            item.insert(QStringLiteral("type"), QStringLiteral("double"));
            item.insert(QStringLiteral("min"), static_cast<double>(sp->minimum));
            item.insert(QStringLiteral("max"), static_cast<double>(sp->maximum));
            item.insert(QStringLiteral("value"), static_cast<double>(g_value_get_float(&gval)));
        } else if (vtype == G_TYPE_STRING) {
            item.insert(QStringLiteral("type"), QStringLiteral("string"));
            const char* s = g_value_get_string(&gval);
            item.insert(QStringLiteral("value"), s ? QString::fromUtf8(s) : QString());
        } else if (G_IS_PARAM_SPEC_ENUM(pspec)) {
            auto* sp = G_PARAM_SPEC_ENUM(pspec);
            GEnumClass* eclass = sp->enum_class;
            const int cur = g_value_get_enum(&gval);
            QString curNick;
            QVariantList enumValues;
            for (guint e = 0; e < eclass->n_values; ++e) {
                const GEnumValue& ev = eclass->values[e];
                QVariantMap evMap;
                const QString nick = QString::fromUtf8(ev.value_nick ? ev.value_nick : "");
                evMap.insert(QStringLiteral("nick"), nick);
                evMap.insert(QStringLiteral("label"),
                             QString::fromUtf8(ev.value_name ? ev.value_name : ""));
                enumValues.append(evMap);
                if (ev.value == cur) {
                    curNick = nick;
                }
            }
            item.insert(QStringLiteral("type"), QStringLiteral("enum"));
            item.insert(QStringLiteral("enumValues"), enumValues);
            item.insert(QStringLiteral("value"), curNick);
        } else {
            supported = false;
        }

        g_value_unset(&gval);

        if (supported) {
            if (saved.contains(name)) {
                item.insert(QStringLiteral("value"), saved.value(name));
            }
            result.append(item);
        }
    }

    g_free(static_cast<gpointer>(specs));
    return result;
}

void CvCamController::applyProperty(GstElement* element, const QString& propName,
                                    const QVariant& value) {
    if (!element) {
        return;
    }
    const QByteArray propUtf8 = propName.toUtf8();
    GParamSpec* pspec =
        g_object_class_find_property(G_OBJECT_GET_CLASS(element), propUtf8.constData());
    if (!pspec) {
        return;
    }

    const GType vtype = G_PARAM_SPEC_VALUE_TYPE(pspec);
    if (G_IS_PARAM_SPEC_ENUM(pspec) || vtype == G_TYPE_STRING) {
        const QByteArray strUtf8 = value.toString().toUtf8();
        gst_util_set_object_arg(G_OBJECT(element), propUtf8.constData(), strUtf8.constData());
    } else if (vtype == G_TYPE_BOOLEAN) {
        g_object_set(G_OBJECT(element), propUtf8.constData(), value.toBool() ? TRUE : FALSE,
                     nullptr);
    } else if (vtype == G_TYPE_INT) {
        g_object_set(G_OBJECT(element), propUtf8.constData(), value.toInt(), nullptr);
    } else if (vtype == G_TYPE_UINT) {
        g_object_set(G_OBJECT(element), propUtf8.constData(), value.toUInt(), nullptr);
    } else if (vtype == G_TYPE_DOUBLE) {
        g_object_set(G_OBJECT(element), propUtf8.constData(), value.toDouble(), nullptr);
    } else if (vtype == G_TYPE_FLOAT) {
        g_object_set(G_OBJECT(element), propUtf8.constData(), value.toFloat(), nullptr);
    }
}

void CvCamController::setPluginProperty(const QString& factoryName, const QString& propName,
                                        const QVariant& value) {
    m_pluginProps[factoryName].insert(propName, value);
    if (GstElement* live = m_liveElements.value(factoryName, nullptr)) {
        applyProperty(live, propName, value);
    }
}

QString CvCamController::saveSnapshot() {
    QImage frame;
    {
        QMutexLocker lock(&m_surfaceMutex);
        if (m_surface) {
            frame = m_surface->currentFrame();
        }
    }
    if (frame.isNull()) {
        setError(QStringLiteral("No live video frame available to snapshot."));
        return {};
    }

    QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (dir.isEmpty() || !QDir(dir).exists()) {
        dir = QDir::currentPath();
    }
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    QString outPath = QDir(dir).filePath(QStringLiteral("cvcam_%1.png").arg(stamp));
    if (!frame.save(outPath, "PNG")) {
        setError(QStringLiteral("Failed to write snapshot to ") + outPath);
        return {};
    }
    clearError();
    return outPath;
}

GstFlowReturn CvCamController::onNewSample(GstElement* sink, gpointer user_data) {
    auto* self = static_cast<CvCamController*>(user_data);
    gstcv::SamplePtr sample(gst_app_sink_pull_sample(GST_APP_SINK(sink)));
    if (!sample) {
        return GST_FLOW_OK;
    }

    GstCaps* caps = gst_sample_get_caps(sample.get());
    GstBuffer* buffer = gst_sample_get_buffer(sample.get());
    GstVideoInfo info{};
    if (caps && buffer && gst_video_info_from_caps(&info, caps)) {
        gstcv::MappedVideoFrame mapped;
        if (mapped.map(&info, buffer, GST_MAP_READ)) {
            GstVideoFrame* vframe = mapped.get();
            const auto* data = static_cast<const uchar*>(GST_VIDEO_FRAME_PLANE_DATA(vframe, 0));
            const int width = GST_VIDEO_FRAME_WIDTH(vframe);
            const int height = GST_VIDEO_FRAME_HEIGHT(vframe);
            const int stride = GST_VIDEO_FRAME_PLANE_STRIDE(vframe, 0);
            const QImage img(data, width, height, stride, QImage::Format_RGBA8888);
            const QImage copy = img.copy();
            mapped.unmap();

            self->m_sampleCounter.fetch_add(1, std::memory_order_relaxed);
            self->m_liveWidth.store(width, std::memory_order_relaxed);
            self->m_liveHeight.store(height, std::memory_order_relaxed);

            QMutexLocker lock(&self->m_surfaceMutex);
            if (self->m_surface) {
                self->m_surface->pushFrame(copy);
            }
        }
    }

    return GST_FLOW_OK;
}

bool CvCamController::start() {
    stop();
    clearError();
    updateV4l2OutputReady();
    emit devicesChanged();

    int width = 1280;
    int height = 720;
    int fps = 30;
    const QRegularExpression re(QStringLiteral("^(\\d+)x(\\d+)@(\\d+)$"));
    const QRegularExpressionMatch match = re.match(m_resolutionPreset);
    if (match.hasMatch()) {
        width = match.captured(1).toInt();
        height = match.captured(2).toInt();
        fps = match.captured(3).toInt();
    }

    gstcv::GstPtr<GstElement> pipeline(gst_pipeline_new("cvcam-gui-pipeline"));
    if (!pipeline) {
        setError(QStringLiteral("Failed to create GStreamer pipeline"));
        return false;
    }

    auto fail = [&](const QString& msg) -> bool {
        if (pipeline) {
            gst_element_set_state(pipeline.get(), GST_STATE_NULL);
            pipeline.reset();
        }
        m_liveElements.clear();
        setError(msg);
        return false;
    };

    std::string err_msg;
    std::vector<GstElement*> chain;

    SourceSpec src_spec;
    src_spec.width = width;
    src_spec.height = height;
    src_spec.fps = fps;
    if (m_selectedInputDevice.startsWith(QLatin1String("test:"))) {
        src_spec.test_pattern = m_selectedInputDevice.mid(5).toStdString();
        src_spec.is_live = true;
    } else {
        src_spec.input_device = m_selectedInputDevice.toStdString();
    }

    if (!append_source_chain(pipeline.get(), chain, src_spec, err_msg)) {
        return fail(QString::fromStdString(err_msg));
    }

    m_liveElements.clear();
    for (const auto& entry : m_plugins) {
        if (!entry.enabled) {
            continue;
        }
        const QByteArray fname = entry.factoryName.toUtf8();
        GstElement* el = add_element(pipeline.get(), fname.constData(), fname.constData(), err_msg);
        if (!el) {
            return fail(QString::fromStdString(err_msg));
        }

        const QVariantMap saved = m_pluginProps.value(entry.factoryName);
        for (auto it = saved.constBegin(); it != saved.constEnd(); ++it) {
            applyProperty(el, it.key(), it.value());
        }
        if (entry.factoryName == QLatin1String("cvoverlay") &&
            m_selectedInputDevice.startsWith(QLatin1String("/dev/")) &&
            !saved.contains(QStringLiteral("v4l2-device"))) {
            const QByteArray dev = m_selectedInputDevice.toUtf8();
            g_object_set(G_OBJECT(el), "v4l2-device", dev.constData(), nullptr);
        }

        m_liveElements.insert(entry.factoryName, el);
        chain.push_back(el);
    }

    GstElement* tee = add_element(pipeline.get(), "tee", "tee", err_msg);
    if (!tee) {
        return fail(QString::fromStdString(err_msg));
    }
    chain.push_back(tee);

    if (!link_elements(chain, err_msg)) {
        return fail(QString::fromStdString(err_msg));
    }

    // Branch 1: QML preview via appsink
    GstElement* q_prev = make_leaky_queue(pipeline.get(), "q_prev", err_msg);
    GstElement* prev_conv = add_element(pipeline.get(), "videoconvert", "prev_conv", err_msg);
    GstElement* prev_caps = add_element(pipeline.get(), "capsfilter", "prev_caps", err_msg);
    GstElement* appsink = add_element(pipeline.get(), "appsink", "prev_sink", err_msg);
    if (!q_prev || !prev_conv || !prev_caps || !appsink) {
        return fail(QString::fromStdString(err_msg));
    }
    if (!set_capsfilter_string(prev_caps, "video/x-raw,format=RGBA", err_msg)) {
        return fail(QString::fromStdString(err_msg));
    }
    g_object_set(G_OBJECT(appsink), "emit-signals", TRUE, "sync", FALSE, "drop", TRUE,
                 "max-buffers", 1, nullptr);
    g_signal_connect(appsink, "new-sample", G_CALLBACK(CvCamController::onNewSample), this);

    if (!link_elements({tee, q_prev, prev_conv, prev_caps, appsink}, err_msg)) {
        return fail(QString::fromStdString(err_msg));
    }

    // Branch 2: Optional V4L2 virtual camera output
    const bool useV4l2Out = m_v4l2OutputEnabled && m_v4l2OutputReady;
    if (useV4l2Out) {
        GstElement* q_out = make_leaky_queue(pipeline.get(), "q_out", err_msg);
        GstElement* out_conv = add_element(pipeline.get(), "videoconvert", "out_conv", err_msg);
        GstElement* out_caps = add_element(pipeline.get(), "capsfilter", "out_caps", err_msg);
        GstElement* v4l2sink = add_element(pipeline.get(), "v4l2sink", "v4l2sink", err_msg);
        if (!q_out || !out_conv || !out_caps || !v4l2sink) {
            return fail(QString::fromStdString(err_msg));
        }
        const std::string out_caps_str = "video/x-raw,format=" + m_sinkFormat.toStdString();
        if (!set_capsfilter_string(out_caps, out_caps_str, err_msg)) {
            return fail(QString::fromStdString(err_msg));
        }
        const QByteArray outDev = m_outputDevice.toUtf8();
        g_object_set(G_OBJECT(v4l2sink), "device", outDev.constData(), "sync", FALSE, nullptr);

        if (!link_elements({tee, q_out, out_conv, out_caps, v4l2sink}, err_msg)) {
            return fail(QString::fromStdString(err_msg));
        }
    }

    m_sampleCounter.store(0, std::memory_order_relaxed);
    m_liveWidth.store(width, std::memory_order_relaxed);
    m_liveHeight.store(height, std::memory_order_relaxed);
    m_lastTelemetryTimeUs = g_get_monotonic_time();
    m_lastTelemetrySamples = 0;
    m_previewFps = 0.0;
    m_liveResolution = QStringLiteral("%1×%2").arg(width).arg(height);

    const GstStateChangeReturn ret = gst_element_set_state(pipeline.get(), GST_STATE_PLAYING);
    if (ret == GST_STATE_CHANGE_FAILURE) {
        return fail(QStringLiteral("Failed to transition pipeline to PLAYING state"));
    }

    m_pipeline = std::move(pipeline);
    m_bus.reset(gst_element_get_bus(m_pipeline.get()));
    m_running = true;
    m_statusText = useV4l2Out ? QStringLiteral("ON AIR · %1 (%2)").arg(m_outputDevice, m_sinkFormat)
                              : QStringLiteral("PREVIEW");
    m_busTimer.start();

    emit runningChanged();
    emit statusChanged();
    emit telemetryChanged();
    return true;
}

void CvCamController::stop() {
    m_busTimer.stop();
    if (m_pipeline) {
        gst_element_set_state(m_pipeline.get(), GST_STATE_NULL);
        m_pipeline.reset();
    }
    m_bus.reset();
    m_liveElements.clear();

    const bool wasRunning = m_running;
    m_running = false;
    m_previewFps = 0.0;
    m_liveResolution.clear();

    {
        QMutexLocker lock(&m_surfaceMutex);
        if (m_surface) {
            m_surface->clear();
        }
    }

    m_statusText = QStringLiteral("Standby");
    if (wasRunning) {
        emit runningChanged();
    }
    emit statusChanged();
    emit telemetryChanged();
}

bool CvCamController::restart() {
    stop();
    return start();
}

void CvCamController::pollBus() {
    if (!m_bus) {
        return;
    }

    // Update live preview FPS every ~500 ms
    const qint64 now_us = g_get_monotonic_time();
    const qint64 elapsed_us = now_us - m_lastTelemetryTimeUs;
    if (elapsed_us >= 500000) {
        const uint64_t samples = m_sampleCounter.load(std::memory_order_relaxed);
        const uint64_t delta = samples - m_lastTelemetrySamples;
        m_previewFps = static_cast<double>(delta) * 1e6 / static_cast<double>(elapsed_us);
        m_lastTelemetrySamples = samples;
        m_lastTelemetryTimeUs = now_us;

        const int w = m_liveWidth.load(std::memory_order_relaxed);
        const int h = m_liveHeight.load(std::memory_order_relaxed);
        if (w > 0 && h > 0) {
            m_liveResolution = QStringLiteral("%1×%2").arg(w).arg(h);
        }
        emit telemetryChanged();
    }

    while (gstcv::MessagePtr msg{gst_bus_pop_filtered(
        m_bus.get(), static_cast<GstMessageType>(GST_MESSAGE_ERROR | GST_MESSAGE_EOS))}) {
        if (GST_MESSAGE_TYPE(msg.get()) == GST_MESSAGE_ERROR) {
            GError* raw_err = nullptr;
            gchar* raw_dbg = nullptr;
            gst_message_parse_error(msg.get(), &raw_err, &raw_dbg);
            gstcv::ErrorPtr err(raw_err);
            gstcv::GlibStrPtr dbg(raw_dbg);
            const QString text =
                err ? QString::fromUtf8(err->message) : QStringLiteral("Pipeline error");
            setError(text);
            stop();
            return;
        }
        if (GST_MESSAGE_TYPE(msg.get()) == GST_MESSAGE_EOS) {
            stop();
            return;
        }
    }
}

void CvCamController::copyToClipboard(const QString& text) const {
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }
}

void CvCamController::setError(const QString& err) {
    if (m_lastError == err) {
        return;
    }
    m_lastError = err;
    emit lastErrorChanged();
}

void CvCamController::clearError() {
    setError(QString());
}

} // namespace cvcam
