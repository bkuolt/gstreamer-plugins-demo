import QtQuick
import QtQuick.Controls

Slider {
    id: control
    required property var theme
    property color activeColor: theme.accent

    implicitWidth: 160
    implicitHeight: 24
    hoverEnabled: true

    background: Rectangle {
        x: control.leftPadding
        y: control.topPadding + control.availableHeight / 2 - height / 2
        width: control.availableWidth
        height: 5
        radius: 2.5
        color: theme.borderSubtle
        border.color: theme.border
        border.width: 1

        Rectangle {
            width: Math.max(height, control.visualPosition * parent.width)
            height: parent.height
            radius: 2.5
            color: control.activeColor
        }
    }

    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: control.topPadding + control.availableHeight / 2 - height / 2
        width: control.pressed ? 17 : (control.hovered ? 16 : 14)
        height: width
        radius: width / 2
        color: "#FFFFFF"
        border.color: control.activeColor
        border.width: 2

        Behavior on width { NumberAnimation { duration: 90 } }
    }
}
