/**
 * @file cv_cam_controller.hpp
 * @brief QML-exposed studio controller managing GStreamer pipelines, plugins, presets, and V4L2
 * devices.
 * @ingroup gstcv_app
 */

#pragma once

#include "common/gst_raii.hpp"

#include <QMap>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>

namespace cvcam {

class VideoSurfaceItem;

/**
 * @brief Singleton QML controller orchestrating camera capture, plugin chains, studio presets,
 * live property updates, telemetry, snapshot export, preview rendering, and virtual camera output.
 */
class CvCamController : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList inputDevices READ inputDevices NOTIFY devicesChanged)
    Q_PROPERTY(QString selectedInputDevice READ selectedInputDevice WRITE setSelectedInputDevice
                   NOTIFY configChanged)
    Q_PROPERTY(QString outputDevice READ outputDevice WRITE setOutputDevice NOTIFY configChanged)
    Q_PROPERTY(QString sinkFormat READ sinkFormat WRITE setSinkFormat NOTIFY configChanged)
    Q_PROPERTY(QString resolutionPreset READ resolutionPreset WRITE setResolutionPreset NOTIFY
                   configChanged)
    Q_PROPERTY(bool v4l2OutputEnabled READ v4l2OutputEnabled WRITE setV4l2OutputEnabled NOTIFY
                   configChanged)
    Q_PROPERTY(bool v4l2OutputReady READ v4l2OutputReady NOTIFY devicesChanged)
    Q_PROPERTY(QString modprobeCommand READ modprobeCommand CONSTANT)

    Q_PROPERTY(QVariantList availablePlugins READ availablePlugins NOTIFY pluginsChanged)
    Q_PROPERTY(int activePluginCount READ activePluginCount NOTIFY pluginsChanged)
    Q_PROPERTY(QString activePreset READ activePreset NOTIFY pluginsChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(double previewFps READ previewFps NOTIFY telemetryChanged)
    Q_PROPERTY(QString liveResolution READ liveResolution NOTIFY telemetryChanged)

public:
    /**
     * @brief Constructs the controller, enumerates V4L2 devices, and discovers local GStreamer
     * plugins.
     * @param parent Optional Qt parent object.
     */
    explicit CvCamController(QObject* parent = nullptr);

    /**
     * @brief Stops any running GStreamer pipeline cleanly on destruction.
     */
    ~CvCamController() override;

    /** @brief Returns discovered V4L2 capture devices plus built-in @c videotestsrc presets. */
    [[nodiscard]] QVariantList inputDevices() const { return m_inputDevices; }

    /** @brief Returns the active input device path or @c "test:<pattern>" identifier. */
    [[nodiscard]] const QString& selectedInputDevice() const { return m_selectedInputDevice; }

    /** @brief Returns the configured V4L2 loopback output device path. */
    [[nodiscard]] const QString& outputDevice() const { return m_outputDevice; }

    /** @brief Returns the negotiated V4L2 sink pixel format (@c YUY2, @c I420, or @c NV12). */
    [[nodiscard]] const QString& sinkFormat() const { return m_sinkFormat; }

    /** @brief Returns the active resolution/FPS preset (e.g. @c "1280x720@30"). */
    [[nodiscard]] const QString& resolutionPreset() const { return m_resolutionPreset; }

    /** @brief Returns @c true when the virtual camera output branch is enabled. */
    [[nodiscard]] bool v4l2OutputEnabled() const { return m_v4l2OutputEnabled; }

    /** @brief Returns @c true when the configured @ref outputDevice is writable. */
    [[nodiscard]] bool v4l2OutputReady() const { return m_v4l2OutputReady; }

    /** @brief Returns the recommended @c modprobe command for @c v4l2loopback (MS Teams
     * compatible). */
    [[nodiscard]] QString modprobeCommand() const;

    /** @brief Returns metadata and toggle state for all discovered video filter elements. */
    [[nodiscard]] QVariantList availablePlugins() const;

    /** @brief Returns the number of currently enabled elements in the pipeline chain. */
    [[nodiscard]] int activePluginCount() const;

    /** @brief Returns the identifier of the last applied studio preset, or @c "custom". */
    [[nodiscard]] const QString& activePreset() const { return m_activePreset; }

    /** @brief Returns @c true while the GStreamer pipeline is active. */
    [[nodiscard]] bool running() const { return m_running; }

    /** @brief Returns the current human-readable stream status string. */
    [[nodiscard]] const QString& statusText() const { return m_statusText; }

    /** @brief Returns the latest error message, or an empty string if none. */
    [[nodiscard]] const QString& lastError() const { return m_lastError; }

    /** @brief Returns the measured preview framerate in frames per second. */
    [[nodiscard]] double previewFps() const { return m_previewFps; }

    /** @brief Returns the live negotiated frame resolution (e.g. @c "1280x720"). */
    [[nodiscard]] const QString& liveResolution() const { return m_liveResolution; }

    /** @brief Selects a new input device or test pattern. */
    void setSelectedInputDevice(const QString& device);

    /** @brief Sets the V4L2 loopback output device path and re-checks availability. */
    void setOutputDevice(const QString& device);

    /** @brief Sets the V4L2 output pixel format. */
    void setSinkFormat(const QString& format);

    /** @brief Sets the capture resolution and framerate preset. */
    void setResolutionPreset(const QString& preset);

    /** @brief Enables or disables the virtual camera output branch. */
    void setV4l2OutputEnabled(bool enabled);

    /** @brief Binds the QML @ref VideoSurfaceItem used for live preview rendering. */
    Q_INVOKABLE void setVideoSurface(QObject* surface);

    /** @brief Re-scans @c /dev/video* devices and updates V4L2 output readiness. */
    Q_INVOKABLE void refreshDevices();

    /** @brief Dynamically loads an external GStreamer plugin shared library (@c .so). */
    Q_INVOKABLE bool loadPluginFile(const QString& pathOrUrl);

    /** @brief Enables or disables a plugin element in the chain (restarts if running). */
    Q_INVOKABLE void setPluginEnabled(const QString& factoryName, bool enabled);

    /** @brief Toggles the expanded property editor state of a plugin card in QML. */
    Q_INVOKABLE void setPluginExpanded(const QString& factoryName, bool expanded);

    /** @brief Disables all non-core bundled studio/effect plugins at once. */
    Q_INVOKABLE void disableAllFancyPlugins();

    /** @brief Disables every plugin in the chain for raw camera pass-through. */
    Q_INVOKABLE void disableAllPlugins();

    /** @brief Applies a curated one-click studio preset (@c clean, @c broadcast, @c privacy,
     * @c cinema, @c cyberpunk, @c telemetry). */
    Q_INVOKABLE void applyPreset(const QString& presetId);

    /** @brief Resets all properties of @p factoryName back to their GObject defaults. */
    Q_INVOKABLE void resetPluginProperties(const QString& factoryName);

    /** @brief Moves a plugin element up or down in the pipeline order by @p delta. */
    Q_INVOKABLE void movePlugin(const QString& factoryName, int delta);

    /** @brief Introspects all read-write GObject properties of @p factoryName for dynamic UI
     * generation. */
    Q_INVOKABLE QVariantList inspectElementProperties(const QString& factoryName) const;

    /** @brief Stores and live-applies a GObject property on a running or stopped element. */
    Q_INVOKABLE void setPluginProperty(const QString& factoryName, const QString& propName,
                                       const QVariant& value);

    /** @brief Saves the current preview frame as a PNG snapshot and returns the saved file path. */
    Q_INVOKABLE QString saveSnapshot();

    /** @brief Builds and starts the GStreamer pipeline. */
    Q_INVOKABLE bool start();

    /** @brief Stops and releases the active GStreamer pipeline. */
    Q_INVOKABLE void stop();

    /** @brief Restarts the GStreamer pipeline cleanly. */
    Q_INVOKABLE bool restart();

    /** @brief Copies @p text to the system clipboard. */
    Q_INVOKABLE void copyToClipboard(const QString& text) const;

    /** @brief Clears @ref lastError. */
    Q_INVOKABLE void clearError();

signals:
    /** @brief Emitted when input device list or V4L2 output readiness changes. */
    void devicesChanged();
    /** @brief Emitted when device, format, or resolution settings change. */
    void configChanged();
    /** @brief Emitted when the discovered plugin list, ordering, or toggles change. */
    void pluginsChanged();
    /** @brief Emitted when pipeline running state changes. */
    void runningChanged();
    /** @brief Emitted when the status bar text changes. */
    void statusChanged();
    /** @brief Emitted when @ref lastError changes. */
    void lastErrorChanged();
    /** @brief Emitted periodically with live preview FPS and negotiated resolution. */
    void telemetryChanged();

private slots:
    void pollBus();

private:
    struct PluginEntry {
        QString factoryName;
        QString pluginName;
        QString category;
        QString longName;
        QString description;
        bool enabled = false;
        bool expanded = false;
    };

    static GstFlowReturn onNewSample(GstElement* sink, gpointer user_data);
    void discoverLocalPlugins();
    void rebuildPluginListFromRegistry();
    void updateV4l2OutputReady();
    void setError(const QString& err);
    void reorderEnabledFront(const QStringList& orderedFactories);
    static void applyProperty(GstElement* element, const QString& propName, const QVariant& value);
    static QString classifyCategory(const QString& factoryName, const QString& klass);
    static bool isCoreFactory(const QString& factoryName);

    QMutex m_surfaceMutex;
    QPointer<VideoSurfaceItem> m_surface;
    QVariantList m_inputDevices;
    QString m_selectedInputDevice = QStringLiteral("test:ball");
    QString m_outputDevice = QStringLiteral("/dev/video10");
    QString m_sinkFormat = QStringLiteral("YUY2");
    QString m_resolutionPreset = QStringLiteral("1280x720@30");
    bool m_v4l2OutputEnabled = true;
    bool m_v4l2OutputReady = false;
    bool m_initialDeviceScanDone = false;

    QStringList m_trackedPluginNames;
    QSet<QString> m_bundledPluginNames;
    QList<PluginEntry> m_plugins;
    QMap<QString, QVariantMap> m_pluginProps;
    QMap<QString, GstElement*> m_liveElements;
    QString m_activePreset = QStringLiteral("custom");

    gstcv::GstPtr<GstElement> m_pipeline;
    gstcv::GstPtr<GstBus> m_bus;
    QTimer m_busTimer;
    bool m_running = false;
    QString m_statusText = QStringLiteral("Standby");
    QString m_lastError;

    std::atomic<uint64_t> m_sampleCounter{0};
    std::atomic<int> m_liveWidth{0};
    std::atomic<int> m_liveHeight{0};
    qint64 m_lastTelemetryTimeUs = 0;
    uint64_t m_lastTelemetrySamples = 0;
    double m_previewFps = 0.0;
    QString m_liveResolution;
};

} // namespace cvcam
