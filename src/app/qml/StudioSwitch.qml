import QtQuick
import QtQuick.Controls

Switch {
    id: control
    required property var theme
    property color activeColor: theme.accent

    implicitWidth: 42
    implicitHeight: 24
    hoverEnabled: true

    indicator: Rectangle {
        implicitWidth: 42
        implicitHeight: 24
        x: control.leftPadding
        y: (control.height - height) / 2
        radius: 12
        color: control.checked ? control.activeColor : theme.cardElevated
        border.color: control.checked ? control.activeColor : (control.hovered ? theme.textMuted : theme.border)
        border.width: 1

        Behavior on color { ColorAnimation { duration: 140 } }
        Behavior on border.color { ColorAnimation { duration: 140 } }

        Rectangle {
            id: knob
            width: 18
            height: 18
            radius: 9
            y: 3
            x: control.checked ? parent.width - width - 3 : 3
            color: control.checked ? "#FFFFFF" : theme.textSecondary

            Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
            Behavior on color { ColorAnimation { duration: 140 } }
        }
    }

    contentItem: Item {
        implicitWidth: 0
        implicitHeight: 0
    }
}
