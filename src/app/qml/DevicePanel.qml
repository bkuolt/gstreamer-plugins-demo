import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import CvCam 1.0

Rectangle {
    id: panel
    required property var theme
    signal toastRequested(string message)

    color: theme.card
    border.color: theme.border
    border.width: 1
    radius: theme.radiusCard
    implicitHeight: contentCol.implicitHeight + 28

    ColumnLayout {
        id: contentCol
        anchors.fill: parent
        anchors.margins: 14
        spacing: 12

        // Section Header
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Rectangle {
                width: 6
                height: 18
                radius: 3
                color: theme.accent
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1
                Label {
                    text: "Camera & Virtual Output"
                    color: theme.textPrimary
                    font.bold: true
                    font.pixelSize: 13
                }
                Label {
                    text: "V4L2 capture & MS Teams loopback"
                    color: theme.textMuted
                    font.pixelSize: 11
                }
            }

            StudioButton {
                theme: panel.theme
                text: "↻ Scan"
                fontSize: 11
                implicitHeight: 28
                onClicked: {
                    CvCamController.refreshDevices()
                    panel.toastRequested("V4L2 devices refreshed")
                }
            }
        }

        // Input source selector
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 5

            Label {
                text: "INPUT SOURCE"
                color: theme.textMuted
                font.pixelSize: 10
                font.bold: true
                font.letterSpacing: 0.8
            }

            StudioComboBox {
                id: inputCombo
                theme: panel.theme
                Layout.fillWidth: true
                model: CvCamController.inputDevices
                textRole: "label"
                valueRole: "path"

                function syncIndex() {
                    if (!model || model.length === 0) return
                    const idx = model.findIndex(d => d.path === CvCamController.selectedInputDevice)
                    currentIndex = Math.max(0, idx)
                }

                Component.onCompleted: syncIndex()
                onModelChanged: syncIndex()

                Connections {
                    target: CvCamController
                    function onConfigChanged() { inputCombo.syncIndex() }
                }

                onActivated: {
                    if (currentValue !== undefined) {
                        CvCamController.selectedInputDevice = currentValue
                        if (CvCamController.running) {
                            CvCamController.restart()
                        }
                    }
                }
            }
        }

        // Resolution quick chips
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 5

            Label {
                text: "RESOLUTION & FRAMERATE"
                color: theme.textMuted
                font.pixelSize: 10
                font.bold: true
                font.letterSpacing: 0.8
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                Repeater {
                    model: [
                        { id: "640x480@30", label: "480p", sub: "30fps" },
                        { id: "1280x720@30", label: "720p HD", sub: "30fps" },
                        { id: "1920x1080@30", label: "1080p", sub: "30fps" }
                    ]
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool active: CvCamController.resolutionPreset === modelData.id
                        Layout.fillWidth: true
                        height: 36
                        radius: theme.radiusControl
                        color: active ? theme.accentSoft : (resMouse.containsMouse ? theme.cardHover : theme.cardElevated)
                        border.color: active ? theme.accent : theme.border
                        border.width: 1

                        Behavior on color { ColorAnimation { duration: 100 } }
                        Behavior on border.color { ColorAnimation { duration: 100 } }

                        Column {
                            anchors.centerIn: parent
                            spacing: 0
                            Label {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: modelData.label
                                color: active ? theme.accent : theme.textPrimary
                                font.bold: active
                                font.pixelSize: 11
                            }
                            Label {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: modelData.sub
                                color: theme.textMuted
                                font.pixelSize: 9
                            }
                        }

                        MouseArea {
                            id: resMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                CvCamController.resolutionPreset = modelData.id
                                if (CvCamController.running) {
                                    CvCamController.restart()
                                }
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: theme.borderSubtle
        }

        // Virtual Camera V4L2 Output toggle
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1
                Label {
                    text: "Virtual Camera Output"
                    color: theme.textPrimary
                    font.bold: true
                    font.pixelSize: 12
                }
                Label {
                    text: "MS Teams / Browser / Zoom via v4l2loopback"
                    color: theme.textMuted
                    font.pixelSize: 10
                }
            }

            StudioSwitch {
                theme: panel.theme
                activeColor: theme.success
                checked: CvCamController.v4l2OutputEnabled
                onToggled: {
                    CvCamController.v4l2OutputEnabled = checked
                    if (CvCamController.running) {
                        CvCamController.restart()
                    }
                }
            }
        }

        // Device path + sink pixel format
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            TextField {
                Layout.fillWidth: true
                implicitHeight: 34
                text: CvCamController.outputDevice
                placeholderText: "/dev/video10"
                color: theme.textPrimary
                placeholderTextColor: theme.textMuted
                font.pixelSize: 12
                leftPadding: 10
                onEditingFinished: CvCamController.outputDevice = text
                background: Rectangle {
                    color: theme.cardElevated
                    border.color: parent.activeFocus ? theme.accent : theme.border
                    border.width: 1
                    radius: theme.radiusControl
                }
            }

            StudioComboBox {
                id: fmtCombo
                theme: panel.theme
                Layout.preferredWidth: 92
                model: ["YUY2", "I420", "NV12"]
                currentIndex: Math.max(0, model.indexOf(CvCamController.sinkFormat))
                onActivated: {
                    CvCamController.sinkFormat = currentText
                    if (CvCamController.running) {
                        CvCamController.restart()
                    }
                }
            }
        }

        // V4L2 readiness banner
        Rectangle {
            Layout.fillWidth: true
            radius: theme.radiusControl
            color: CvCamController.v4l2OutputReady ? theme.successSoft : theme.warningSoft
            border.color: CvCamController.v4l2OutputReady ? theme.success : theme.warning
            border.width: 1
            implicitHeight: statusCol.implicitHeight + 18

            ColumnLayout {
                id: statusCol
                anchors.fill: parent
                anchors.margins: 9
                spacing: 7

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 7

                    Rectangle {
                        width: 8
                        height: 8
                        radius: 4
                        color: CvCamController.v4l2OutputReady ? theme.success : theme.warning
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        font.pixelSize: 11
                        font.bold: true
                        color: CvCamController.v4l2OutputReady ? theme.success : theme.warning
                        text: CvCamController.v4l2OutputReady
                              ? "Loopback ready on " + CvCamController.outputDevice + " (" + CvCamController.sinkFormat + ")"
                              : "v4l2loopback not detected on " + CvCamController.outputDevice
                    }
                }

                RowLayout {
                    visible: !CvCamController.v4l2OutputReady
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        text: "Load module with exclusive_caps=1 for MS Teams"
                        color: theme.textSecondary
                        font.pixelSize: 10
                        wrapMode: Text.WordWrap
                    }

                    StudioButton {
                        theme: panel.theme
                        text: "Copy modprobe"
                        fontSize: 11
                        implicitHeight: 26
                        onClicked: {
                            CvCamController.copyToClipboard(CvCamController.modprobeCommand)
                            panel.toastRequested("Copied v4l2loopback modprobe command")
                        }
                    }
                }
            }
        }
    }
}
