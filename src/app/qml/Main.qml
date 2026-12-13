import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import CvCam 1.0

ApplicationWindow {
    id: root
    visible: true
    width: 1360
    height: 840
    minimumWidth: 640
    minimumHeight: 620
    color: appTheme.bg
    title: "CV Virtual Cam Studio"

    Theme { id: appTheme }

    readonly property bool wideLayout: width >= 960
    property bool sidebarVisible: true
    property int sidebarTab: 0  // 0 = Plugins, 1 = Camera & Output
    property string activeCategory: "All"
    property string toastMessage: ""

    function showToast(msg) {
        toastMessage = msg
        toastTimer.restart()
    }

    function countForCategory(cat) {
        const list = CvCamController.availablePlugins
        if (!list) return 0
        if (cat === "All") return list.length
        if (cat === "Active") return CvCamController.activePluginCount
        let n = 0
        for (let i = 0; i < list.length; ++i) {
            if (list[i].category === cat) ++n
        }
        return n
    }

    function focusPluginCard(factoryName) {
        sidebarVisible = true
        sidebarTab = 0
        activeCategory = "Active"
        pluginSearch.text = ""
        CvCamController.setPluginExpanded(factoryName, true)
    }

    Timer {
        id: toastTimer
        interval: 2600
        onTriggered: root.toastMessage = ""
    }

    Shortcut {
        sequence: "Space"
        context: Qt.ApplicationShortcut
        enabled: !(activeFocusItem instanceof TextInput)
        onActivated: CvCamController.running ? CvCamController.stop() : CvCamController.start()
    }

    Shortcut {
        sequence: "M"
        context: Qt.ApplicationShortcut
        enabled: !(activeFocusItem instanceof TextInput)
        onActivated: {
            videoSurface.mirrored = !videoSurface.mirrored
            root.showToast(videoSurface.mirrored ? "Preview mirrored" : "Preview unmirrored")
        }
    }

    FileDialog {
        id: pluginFileDialog
        title: "Load GStreamer Plugin (.so)"
        nameFilters: ["Shared Libraries (*.so)"]
        onAccepted: {
            if (CvCamController.loadPluginFile(selectedFile)) {
                root.showToast("Loaded external GStreamer plugin")
            }
        }
    }

    // Top Studio Header Bar
    header: Rectangle {
        height: 60
        color: appTheme.surface

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: appTheme.borderSubtle
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 12

            // Brand Lens Emblem + Title
            RowLayout {
                spacing: 10

                Rectangle {
                    width: 34
                    height: 34
                    radius: 10
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "#1D4ED8" }
                        GradientStop { position: 1.0; color: "#0EA5E9" }
                    }
                    border.color: "#60A5FA"
                    border.width: 1

                    Rectangle {
                        anchors.centerIn: parent
                        width: 16
                        height: 16
                        radius: 8
                        color: "transparent"
                        border.color: "#FFFFFF"
                        border.width: 2

                        Rectangle {
                            anchors.centerIn: parent
                            width: 6
                            height: 6
                            radius: 3
                            color: CvCamController.running ? "#34D399" : "#E0F2FE"
                        }
                    }
                }

                ColumnLayout {
                    spacing: 0
                    Label {
                        text: "CV Virtual Cam Studio"
                        color: appTheme.textPrimary
                        font.bold: true
                        font.pixelSize: 15
                    }
                    Label {
                        text: CvCamController.availablePlugins.length + " OpenCV GStreamer Elements"
                        color: appTheme.textMuted
                        font.pixelSize: 10
                    }
                }
            }

            // Live Status & Telemetry Pill
            Rectangle {
                radius: appTheme.radiusPill
                color: CvCamController.running
                       ? (CvCamController.v4l2OutputEnabled && CvCamController.v4l2OutputReady
                          ? appTheme.successSoft : appTheme.accentSoft)
                       : appTheme.card
                border.color: CvCamController.running
                              ? (CvCamController.v4l2OutputEnabled && CvCamController.v4l2OutputReady
                                 ? appTheme.success : appTheme.accent)
                              : appTheme.border
                border.width: 1
                implicitHeight: 30
                implicitWidth: statusRow.implicitWidth + 24

                RowLayout {
                    id: statusRow
                    anchors.centerIn: parent
                    spacing: 8

                    Rectangle {
                        id: liveDot
                        width: 8
                        height: 8
                        radius: 4
                        color: CvCamController.running
                               ? (CvCamController.v4l2OutputEnabled && CvCamController.v4l2OutputReady
                                  ? appTheme.success : appTheme.accent)
                               : appTheme.textMuted

                        SequentialAnimation on opacity {
                            running: CvCamController.running
                            loops: Animation.Infinite
                            NumberAnimation { from: 1.0; to: 0.25; duration: 750; easing.type: Easing.InOutSine }
                            NumberAnimation { from: 0.25; to: 1.0; duration: 750; easing.type: Easing.InOutSine }
                        }
                    }

                    Label {
                        text: CvCamController.statusText
                        color: appTheme.textPrimary
                        font.bold: true
                        font.pixelSize: 11
                    }

                    Label {
                        visible: CvCamController.running && CvCamController.liveResolution.length > 0
                        text: "· " + CvCamController.liveResolution +
                              (CvCamController.previewFps > 0.1
                               ? " · " + CvCamController.previewFps.toFixed(1) + " FPS"
                               : "")
                        color: appTheme.textSecondary
                        font.family: "monospace"
                        font.pixelSize: 11
                    }
                }
            }

            Item { Layout.fillWidth: true }

            StudioButton {
                theme: appTheme
                text: "📷 Snapshot"
                enabled: CvCamController.running
                onClicked: {
                    const saved = CvCamController.saveSnapshot()
                    if (saved.length > 0) {
                        root.showToast("Saved snapshot: " + saved)
                    }
                }
            }

            StudioButton {
                theme: appTheme
                text: "+ Load .so"
                onClicked: pluginFileDialog.open()
            }

            StudioButton {
                theme: appTheme
                variant: "ghost"
                text: root.sidebarVisible ? "◧ Hide Panel" : "◧ Show Panel"
                onClicked: root.sidebarVisible = !root.sidebarVisible
            }

            StudioButton {
                theme: appTheme
                variant: CvCamController.running ? "danger" : "accent"
                pill: true
                implicitWidth: 132
                implicitHeight: 36
                fontSize: 13
                text: CvCamController.running ? "■ Stop Stream" : "▶ Start Stream"
                onClicked: CvCamController.running ? CvCamController.stop() : CvCamController.start()
            }
        }
    }

    // Main Workspace
    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Error notification banner
        Rectangle {
            visible: CvCamController.lastError.length > 0
            Layout.fillWidth: true
            implicitHeight: errRow.implicitHeight + 16
            color: appTheme.dangerSoft
            border.color: appTheme.danger
            border.width: 1

            RowLayout {
                id: errRow
                anchors.fill: parent
                anchors.margins: 8
                spacing: 10
                Label {
                    text: "⚠"
                    color: appTheme.danger
                    font.pixelSize: 15
                }
                Label {
                    Layout.fillWidth: true
                    text: CvCamController.lastError
                    color: "#FECDD3"
                    wrapMode: Text.WordWrap
                    font.pixelSize: 12
                }
                StudioButton {
                    theme: appTheme
                    text: "Dismiss"
                    fontSize: 11
                    implicitHeight: 26
                    onClicked: CvCamController.clearError()
                }
            }
        }

        // Main Split Stage + Studio Sidebar
        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 14
            columns: (root.wideLayout && root.sidebarVisible) ? 2 : 1
            columnSpacing: 14
            rowSpacing: 14

            // LEFT STAGE: Presets + Viewport + Signal Chain
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: root.wideLayout || !root.sidebarVisible
                Layout.preferredHeight: (root.wideLayout || !root.sidebarVisible)
                                        ? -1 : Math.max(320, root.height * 0.48)
                spacing: 10

                // Studio Quick Presets Strip
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 46
                    color: appTheme.surface
                    border.color: appTheme.borderSubtle
                    border.width: 1
                    radius: appTheme.radiusCard

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 8

                        Label {
                            text: "PRESETS"
                            color: appTheme.textMuted
                            font.pixelSize: 10
                            font.bold: true
                            font.letterSpacing: 1.0
                        }

                        Flickable {
                            Layout.fillWidth: true
                            implicitHeight: 30
                            contentWidth: presetRow.implicitWidth
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds

                            Row {
                                id: presetRow
                                spacing: 6
                                anchors.verticalCenter: parent.verticalCenter

                                Repeater {
                                    model: [
                                        { id: "clean",     label: "Clean Cam",     dot: "#94A3B8" },
                                        { id: "broadcast", label: "Broadcast Pro", dot: "#10B981" },
                                        { id: "privacy",   label: "Privacy Call",  dot: "#38BDF8" },
                                        { id: "cinema",    label: "Cinema Look",   dot: "#F59E0B" },
                                        { id: "cyberpunk", label: "Cyberpunk FX",  dot: "#C084FC" },
                                        { id: "telemetry", label: "Telemetry HUD", dot: "#FB7185" }
                                    ]
                                    delegate: Rectangle {
                                        required property var modelData
                                        readonly property bool active: CvCamController.activePreset === modelData.id
                                        height: 28
                                        width: pRow.implicitWidth + 20
                                        radius: appTheme.radiusPill
                                        color: active ? appTheme.accentSoft
                                             : (pMouse.containsMouse ? appTheme.cardHover : appTheme.card)
                                        border.color: active ? modelData.dot : appTheme.border
                                        border.width: 1

                                        Behavior on color { ColorAnimation { duration: 100 } }
                                        Behavior on border.color { ColorAnimation { duration: 100 } }

                                        Row {
                                            id: pRow
                                            anchors.centerIn: parent
                                            spacing: 6
                                            Rectangle {
                                                width: 7
                                                height: 7
                                                radius: 3.5
                                                anchors.verticalCenter: parent.verticalCenter
                                                color: modelData.dot
                                            }
                                            Text {
                                                text: modelData.label
                                                color: active ? appTheme.textPrimary : appTheme.textSecondary
                                                font.pixelSize: 11
                                                font.bold: active
                                            }
                                        }

                                        MouseArea {
                                            id: pMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                CvCamController.applyPreset(modelData.id)
                                                root.showToast("Applied preset: " + modelData.label)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Cinema Video Viewport
                Rectangle {
                    id: viewportFrame
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: "#06090E"
                    border.color: CvCamController.running
                                  ? (CvCamController.v4l2OutputEnabled && CvCamController.v4l2OutputReady
                                     ? Qt.rgba(0.06, 0.72, 0.50, 0.65)
                                     : Qt.rgba(0.22, 0.74, 0.97, 0.55))
                                  : appTheme.border
                    border.width: CvCamController.running ? 2 : 1
                    radius: appTheme.radiusCard
                    clip: true

                    Behavior on border.color { ColorAnimation { duration: 200 } }

                    VideoSurface {
                        id: videoSurface
                        anchors.fill: parent
                        anchors.margins: 2
                        Component.onCompleted: CvCamController.setVideoSurface(videoSurface)
                    }

                    // Floating Top-Left Live HUD Badge
                    Rectangle {
                        visible: CvCamController.running
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.margins: 12
                        radius: appTheme.radiusPill
                        color: Qt.rgba(0.05, 0.07, 0.11, 0.78)
                        border.color: Qt.rgba(1, 1, 1, 0.14)
                        border.width: 1
                        implicitWidth: hudBadgeRow.implicitWidth + 20
                        implicitHeight: 26

                        RowLayout {
                            id: hudBadgeRow
                            anchors.centerIn: parent
                            spacing: 8
                            Label {
                                text: videoSurface.paused ? "PAUSED" : "LIVE"
                                color: videoSurface.paused ? appTheme.warning : appTheme.success
                                font.bold: true
                                font.pixelSize: 10
                            }
                            Label {
                                text: CvCamController.liveResolution +
                                      (CvCamController.previewFps > 0.1
                                       ? " · " + CvCamController.previewFps.toFixed(1) + " fps"
                                       : "") +
                                      " · " + CvCamController.activePluginCount + " FX"
                                color: appTheme.textPrimary
                                font.family: "monospace"
                                font.pixelSize: 10
                            }
                        }
                    }

                    // Floating Bottom-Center Quick Controls Dock
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 12
                        radius: appTheme.radiusPill
                        color: Qt.rgba(0.06, 0.09, 0.14, 0.86)
                        border.color: Qt.rgba(1, 1, 1, 0.14)
                        border.width: 1
                        implicitWidth: dockRow.implicitWidth + 16
                        implicitHeight: 36

                        RowLayout {
                            id: dockRow
                            anchors.centerIn: parent
                            spacing: 6

                            StudioButton {
                                theme: appTheme
                                variant: videoSurface.mirrored ? "accent" : "ghost"
                                pill: true
                                implicitHeight: 26
                                fontSize: 11
                                text: "⇄ Mirror"
                                onClicked: {
                                    videoSurface.mirrored = !videoSurface.mirrored
                                    root.showToast(videoSurface.mirrored ? "Preview mirrored" : "Preview unmirrored")
                                }
                            }

                            StudioButton {
                                theme: appTheme
                                variant: videoSurface.paused ? "accent" : "ghost"
                                pill: true
                                implicitHeight: 26
                                fontSize: 11
                                enabled: CvCamController.running
                                text: videoSurface.paused ? "▶ Resume" : "⏸ Freeze"
                                onClicked: videoSurface.paused = !videoSurface.paused
                            }

                            StudioButton {
                                theme: appTheme
                                variant: "ghost"
                                pill: true
                                implicitHeight: 26
                                fontSize: 11
                                enabled: CvCamController.running
                                text: "📷 Capture"
                                onClicked: {
                                    const saved = CvCamController.saveSnapshot()
                                    if (saved.length > 0) {
                                        root.showToast("Saved snapshot: " + saved)
                                    }
                                }
                            }

                            StudioButton {
                                theme: appTheme
                                variant: "ghost"
                                pill: true
                                implicitHeight: 26
                                fontSize: 11
                                text: "Bypass All"
                                onClicked: {
                                    CvCamController.disableAllPlugins()
                                    root.showToast("All plugins bypassed (raw feed)")
                                }
                            }
                        }
                    }
                }

                // Live Signal Pipeline Flow Bar
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 42
                    color: appTheme.surface
                    border.color: appTheme.borderSubtle
                    border.width: 1
                    radius: appTheme.radiusCard

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 8

                        Label {
                            text: "SIGNAL"
                            color: appTheme.textMuted
                            font.pixelSize: 10
                            font.bold: true
                            font.letterSpacing: 1.0
                        }

                        Flickable {
                            Layout.fillWidth: true
                            implicitHeight: 26
                            contentWidth: chainRow.implicitWidth
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds

                            Row {
                                id: chainRow
                                spacing: 5
                                anchors.verticalCenter: parent.verticalCenter

                                // Source node
                                Rectangle {
                                    height: 24
                                    width: srcLbl.implicitWidth + 16
                                    radius: 6
                                    color: appTheme.cardElevated
                                    border.color: appTheme.border
                                    Text {
                                        id: srcLbl
                                        anchors.centerIn: parent
                                        text: CvCamController.selectedInputDevice
                                        color: appTheme.textSecondary
                                        font.pixelSize: 10
                                        font.family: "monospace"
                                    }
                                }

                                // Active plugins in execution order
                                Repeater {
                                    model: CvCamController.availablePlugins
                                    delegate: Row {
                                        required property var modelData
                                        visible: Boolean(modelData.enabled)
                                        spacing: 5

                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: "→"
                                            color: appTheme.textMuted
                                            font.pixelSize: 11
                                        }

                                        Rectangle {
                                            id: signalChip
                                            readonly property color c: appTheme.categoryColor(modelData.category)
                                            height: 24
                                            width: chipLbl.implicitWidth + 16
                                            radius: 6
                                            color: appTheme.categoryBg(modelData.category)
                                            border.color: chipMouse.containsMouse ? "#FFFFFF" : signalChip.c
                                            border.width: 1

                                            Text {
                                                id: chipLbl
                                                anchors.centerIn: parent
                                                text: modelData.factoryName
                                                color: signalChip.c
                                                font.pixelSize: 10
                                                font.bold: true
                                                font.family: "monospace"
                                            }

                                            MouseArea {
                                                id: chipMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: root.focusPluginCard(modelData.factoryName)
                                            }
                                        }
                                    }
                                }

                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "→"
                                    color: appTheme.textMuted
                                    font.pixelSize: 11
                                }

                                // Sink node
                                Rectangle {
                                    height: 24
                                    width: sinkLbl.implicitWidth + 16
                                    radius: 6
                                    color: (CvCamController.v4l2OutputEnabled && CvCamController.v4l2OutputReady)
                                           ? appTheme.successSoft : appTheme.cardElevated
                                    border.color: (CvCamController.v4l2OutputEnabled && CvCamController.v4l2OutputReady)
                                                  ? appTheme.success : appTheme.border
                                    Text {
                                        id: sinkLbl
                                        anchors.centerIn: parent
                                        text: (CvCamController.v4l2OutputEnabled && CvCamController.v4l2OutputReady)
                                              ? "Preview + " + CvCamController.outputDevice
                                              : "Studio Preview"
                                        color: (CvCamController.v4l2OutputEnabled && CvCamController.v4l2OutputReady)
                                               ? appTheme.success : appTheme.textSecondary
                                        font.pixelSize: 10
                                        font.family: "monospace"
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // RIGHT STUDIO INSPECTOR SIDEBAR
            Rectangle {
                visible: root.sidebarVisible
                Layout.preferredWidth: root.wideLayout ? 430 : -1
                Layout.fillWidth: !root.wideLayout
                Layout.fillHeight: true
                color: appTheme.surface
                border.color: appTheme.borderSubtle
                border.width: 1
                radius: appTheme.radiusCard
                clip: true

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 10

                    // Segmented Tab Switcher
                    Rectangle {
                        Layout.fillWidth: true
                        height: 38
                        radius: 10
                        color: appTheme.bg
                        border.color: appTheme.borderSubtle
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 3
                            spacing: 4

                            Repeater {
                                model: [
                                    { idx: 0, label: "Effects Chain (" + CvCamController.activePluginCount + "/" + CvCamController.availablePlugins.length + ")" },
                                    { idx: 1, label: "Camera & Output" }
                                ]
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool selected: root.sidebarTab === modelData.idx
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    radius: 7
                                    color: selected ? appTheme.cardElevated : "transparent"
                                    border.color: selected ? appTheme.border : "transparent"
                                    border.width: 1

                                    Behavior on color { ColorAnimation { duration: 110 } }

                                    Text {
                                        anchors.centerIn: parent
                                        text: modelData.label
                                        color: selected ? appTheme.textPrimary : appTheme.textMuted
                                        font.bold: selected
                                        font.pixelSize: 12
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.sidebarTab = modelData.idx
                                    }
                                }
                            }
                        }
                    }

                    // TAB 0: Effects & Plugin Chain
                    ColumnLayout {
                        visible: root.sidebarTab === 0
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 10

                        // Search + Reset FX row
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            TextField {
                                id: pluginSearch
                                Layout.fillWidth: true
                                implicitHeight: 34
                                placeholderText: "Search 24 plugins..."
                                color: appTheme.textPrimary
                                placeholderTextColor: appTheme.textMuted
                                font.pixelSize: 12
                                leftPadding: 10
                                rightPadding: clearSearchBtn.visible ? 28 : 10
                                background: Rectangle {
                                    color: appTheme.card
                                    border.color: parent.activeFocus ? appTheme.accent : appTheme.border
                                    border.width: 1
                                    radius: appTheme.radiusControl
                                }

                                Text {
                                    id: clearSearchBtn
                                    visible: pluginSearch.text.length > 0
                                    anchors.right: parent.right
                                    anchors.rightMargin: 9
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "✕"
                                    color: appTheme.textMuted
                                    font.pixelSize: 12
                                    MouseArea {
                                        anchors.fill: parent
                                        anchors.margins: -4
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: pluginSearch.text = ""
                                    }
                                }
                            }

                            StudioButton {
                                theme: appTheme
                                text: "Reset FX"
                                fontSize: 11
                                implicitHeight: 34
                                onClicked: {
                                    CvCamController.disableAllFancyPlugins()
                                    root.showToast("Disabled studio/FX plugins (kept core)")
                                }
                            }
                        }

                        // Category Filter Pills with Live Counts
                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            Repeater {
                                model: ["All", "Active", "Core", "Studio", "Optics", "FX", "Telemetry"]
                                delegate: Rectangle {
                                    required property string modelData
                                    readonly property bool selected: root.activeCategory === modelData
                                    readonly property color chipAccent:
                                        (modelData === "All" || modelData === "Active")
                                        ? appTheme.accent : appTheme.categoryColor(modelData)
                                    height: 25
                                    width: catPillLbl.implicitWidth + 18
                                    radius: appTheme.radiusPill
                                    color: selected ? chipAccent
                                         : (catMouse.containsMouse ? appTheme.cardHover : appTheme.card)
                                    border.color: selected ? chipAccent : appTheme.border
                                    border.width: 1

                                    Behavior on color { ColorAnimation { duration: 100 } }

                                    Text {
                                        id: catPillLbl
                                        anchors.centerIn: parent
                                        text: modelData + " " + root.countForCategory(modelData)
                                        color: selected ? "#06090E" : appTheme.textSecondary
                                        font.pixelSize: 10
                                        font.bold: selected
                                    }

                                    MouseArea {
                                        id: catMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.activeCategory = modelData
                                    }
                                }
                            }
                        }

                        // Scrollable Plugin Cards
                        ScrollView {
                            id: pluginScroll
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                            ColumnLayout {
                                width: pluginScroll.availableWidth
                                spacing: 8

                                Repeater {
                                    model: CvCamController.availablePlugins
                                    delegate: PluginCard {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        theme: appTheme
                                        pluginData: modelData
                                        onToastRequested: function(msg) { root.showToast(msg) }
                                        visible: {
                                            const q = pluginSearch.text.trim().toLowerCase()
                                            const matchSearch = q.length === 0 ||
                                                modelData.factoryName.toLowerCase().indexOf(q) !== -1 ||
                                                modelData.longName.toLowerCase().indexOf(q) !== -1 ||
                                                modelData.category.toLowerCase().indexOf(q) !== -1
                                            if (!matchSearch) return false
                                            if (root.activeCategory === "All") return true
                                            if (root.activeCategory === "Active") return Boolean(modelData.enabled)
                                            return modelData.category === root.activeCategory
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // TAB 1: Camera & MS Teams Output
                    ScrollView {
                        id: deviceScroll
                        visible: root.sidebarTab === 1
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                        ColumnLayout {
                            width: deviceScroll.availableWidth
                            spacing: 12

                            DevicePanel {
                                Layout.fillWidth: true
                                theme: appTheme
                                onToastRequested: function(msg) { root.showToast(msg) }
                            }

                            // Keyboard Shortcuts Reference Card
                            Rectangle {
                                Layout.fillWidth: true
                                color: appTheme.card
                                border.color: appTheme.borderSubtle
                                border.width: 1
                                radius: appTheme.radiusCard
                                implicitHeight: hintCol.implicitHeight + 24

                                ColumnLayout {
                                    id: hintCol
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 6

                                    Label {
                                        text: "STUDIO SHORTCUTS"
                                        color: appTheme.textMuted
                                        font.pixelSize: 10
                                        font.bold: true
                                        font.letterSpacing: 0.8
                                    }

                                    Label {
                                        text: "Space  —  Start / Stop live stream"
                                        color: appTheme.textSecondary
                                        font.pixelSize: 11
                                        font.family: "monospace"
                                    }
                                    Label {
                                        text: "M      —  Toggle preview mirror"
                                        color: appTheme.textSecondary
                                        font.pixelSize: 11
                                        font.family: "monospace"
                                    }
                                    Label {
                                        text: "Click any Signal Chain chip to jump & tune"
                                        color: appTheme.textMuted
                                        font.pixelSize: 11
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Floating Toast Notification
    Rectangle {
        id: toast
        visible: opacity > 0.01
        opacity: root.toastMessage.length > 0 ? 1.0 : 0.0
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 20
        radius: appTheme.radiusPill
        color: appTheme.cardElevated
        border.color: appTheme.accent
        border.width: 1
        implicitWidth: toastLabel.implicitWidth + 28
        implicitHeight: 34

        Behavior on opacity { NumberAnimation { duration: 160 } }

        Label {
            id: toastLabel
            anchors.centerIn: parent
            text: root.toastMessage
            color: appTheme.textPrimary
            font.pixelSize: 12
        }
    }
}
