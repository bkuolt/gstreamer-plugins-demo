import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import CvCam 1.0

Rectangle {
    id: card
    required property var pluginData
    required property var theme
    property var propList: []
    signal toastRequested(string message)

    readonly property color catColor: theme.categoryColor(pluginData.category)
    readonly property color catBg: theme.categoryBg(pluginData.category)

    color: pluginData.enabled ? "#131C2B" : theme.card
    border.color: pluginData.enabled ? catColor : (headerMouse.containsMouse ? theme.border : theme.borderSubtle)
    border.width: 1
    radius: theme.radiusCard
    implicitHeight: cardCol.implicitHeight + 20
    clip: true

    Behavior on color { ColorAnimation { duration: 140 } }
    Behavior on border.color { ColorAnimation { duration: 140 } }

    function reloadProps() {
        propList = CvCamController.inspectElementProperties(pluginData.factoryName)
    }

    Component.onCompleted: reloadProps()

    Connections {
        target: CvCamController
        function onPluginsChanged() { card.reloadProps() }
    }

    // Left glowing accent strip when plugin is active
    Rectangle {
        width: 3
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: 8
        anchors.bottomMargin: 8
        radius: 2
        color: card.catColor
        opacity: pluginData.enabled ? 1.0 : 0.0
        Behavior on opacity { NumberAnimation { duration: 140 } }
    }

    ColumnLayout {
        id: cardCol
        anchors.fill: parent
        anchors.leftMargin: 13
        anchors.rightMargin: 10
        anchors.topMargin: 10
        anchors.bottomMargin: 10
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Item {
                Layout.fillWidth: true
                implicitHeight: headerCol.implicitHeight

                MouseArea {
                    id: headerMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: CvCamController.setPluginExpanded(
                        pluginData.factoryName,
                        !pluginData.expanded
                    )
                }

                ColumnLayout {
                    id: headerCol
                    anchors.fill: parent
                    spacing: 3

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Label {
                            text: pluginData.expanded ? "▾" : "▸"
                            color: pluginData.enabled ? card.catColor : theme.textMuted
                            font.pixelSize: 12
                        }

                        Label {
                            text: pluginData.factoryName
                            color: theme.textPrimary
                            font.bold: true
                            font.pixelSize: 13
                        }

                        Rectangle {
                            color: card.catBg
                            border.color: Qt.rgba(card.catColor.r, card.catColor.g, card.catColor.b, 0.45)
                            border.width: 1
                            radius: theme.radiusPill
                            implicitWidth: catText.implicitWidth + 12
                            implicitHeight: 18

                            Label {
                                id: catText
                                anchors.centerIn: parent
                                text: pluginData.category
                                color: card.catColor
                                font.pixelSize: 9
                                font.bold: true
                            }
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: pluginData.longName
                        color: theme.textMuted
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                }
            }

            // Reorder up/down
            StudioButton {
                theme: card.theme
                variant: "ghost"
                text: "↑"
                fontSize: 12
                implicitWidth: 26
                implicitHeight: 26
                leftPadding: 0
                rightPadding: 0
                onClicked: CvCamController.movePlugin(pluginData.factoryName, -1)
            }

            StudioButton {
                theme: card.theme
                variant: "ghost"
                text: "↓"
                fontSize: 12
                implicitWidth: 26
                implicitHeight: 26
                leftPadding: 0
                rightPadding: 0
                onClicked: CvCamController.movePlugin(pluginData.factoryName, 1)
            }

            StudioSwitch {
                theme: card.theme
                activeColor: card.catColor
                checked: pluginData.enabled
                onToggled: CvCamController.setPluginEnabled(pluginData.factoryName, checked)
            }
        }

        // Expanded inspector parameters
        ColumnLayout {
            visible: pluginData.expanded
            Layout.fillWidth: true
            spacing: 10

            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: theme.borderSubtle
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: pluginData.description || pluginData.longName
                    color: theme.textMuted
                    font.pixelSize: 10
                    wrapMode: Text.WordWrap
                }

                StudioButton {
                    theme: card.theme
                    text: "↺ Reset"
                    fontSize: 10
                    implicitHeight: 24
                    leftPadding: 8
                    rightPadding: 8
                    onClicked: {
                        CvCamController.resetPluginProperties(pluginData.factoryName)
                        card.toastRequested("Reset " + pluginData.factoryName + " to defaults")
                    }
                }
            }

            Repeater {
                model: card.propList
                delegate: ColumnLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 4

                    // Boolean property
                    RowLayout {
                        visible: modelData.type === "bool"
                        Layout.fillWidth: true
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Label {
                                text: modelData.name
                                color: theme.textSecondary
                                font.pixelSize: 12
                                font.bold: true
                            }
                            Label {
                                visible: Boolean(modelData.blurb)
                                Layout.fillWidth: true
                                text: String(modelData.blurb || "")
                                color: theme.textMuted
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }
                        }
                        StudioSwitch {
                            theme: card.theme
                            activeColor: card.catColor
                            checked: Boolean(modelData.value)
                            onToggled: CvCamController.setPluginProperty(
                                pluginData.factoryName,
                                modelData.name,
                                checked
                            )
                        }
                    }

                    // Numeric property (int / double)
                    ColumnLayout {
                        visible: modelData.type === "int" || modelData.type === "double"
                        Layout.fillWidth: true
                        spacing: 3

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                text: modelData.name
                                color: theme.textSecondary
                                font.pixelSize: 12
                                font.bold: true
                                Layout.fillWidth: true
                            }
                            Rectangle {
                                color: theme.surface
                                border.color: theme.borderSubtle
                                radius: 5
                                implicitWidth: valLabel.implicitWidth + 12
                                implicitHeight: 20
                                Label {
                                    id: valLabel
                                    anchors.centerIn: parent
                                    text: modelData.type === "int"
                                          ? String(Math.round(numSlider.value))
                                          : numSlider.value.toFixed(2)
                                    color: card.catColor
                                    font.pixelSize: 11
                                    font.family: "monospace"
                                    font.bold: true
                                }
                            }
                        }

                        StudioSlider {
                            id: numSlider
                            theme: card.theme
                            activeColor: card.catColor
                            Layout.fillWidth: true
                            from: Number(modelData.min)
                            to: Number(modelData.max)
                            stepSize: modelData.type === "int" ? 1 : 0.01
                            value: Number(modelData.value)
                            onMoved: CvCamController.setPluginProperty(
                                pluginData.factoryName,
                                modelData.name,
                                modelData.type === "int" ? Math.round(value) : value
                            )
                        }
                    }

                    // Enum property
                    RowLayout {
                        visible: modelData.type === "enum"
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            text: modelData.name
                            color: theme.textSecondary
                            font.pixelSize: 12
                            font.bold: true
                            Layout.fillWidth: true
                        }
                        StudioComboBox {
                            id: enumCombo
                            theme: card.theme
                            Layout.preferredWidth: 152
                            implicitHeight: 30
                            model: modelData.enumValues || []
                            textRole: "nick"
                            valueRole: "nick"
                            Component.onCompleted: {
                                if (model && model.length > 0) {
                                    currentIndex = Math.max(
                                        0,
                                        model.findIndex(e => e.nick === modelData.value)
                                    )
                                }
                            }
                            onActivated: {
                                if (currentValue !== undefined) {
                                    CvCamController.setPluginProperty(
                                        pluginData.factoryName,
                                        modelData.name,
                                        currentValue
                                    )
                                }
                            }
                        }
                    }

                    // String property
                    ColumnLayout {
                        visible: modelData.type === "string"
                        Layout.fillWidth: true
                        spacing: 3
                        Label {
                            text: modelData.name
                            color: theme.textSecondary
                            font.pixelSize: 12
                            font.bold: true
                        }
                        TextField {
                            Layout.fillWidth: true
                            implicitHeight: 32
                            text: String(modelData.value || "")
                            color: theme.textPrimary
                            placeholderTextColor: theme.textMuted
                            font.pixelSize: 12
                            leftPadding: 10
                            onEditingFinished: CvCamController.setPluginProperty(
                                pluginData.factoryName,
                                modelData.name,
                                text
                            )
                            background: Rectangle {
                                color: theme.cardElevated
                                border.color: parent.activeFocus ? card.catColor : theme.border
                                border.width: 1
                                radius: theme.radiusControl
                            }
                        }
                    }
                }
            }
        }
    }
}
