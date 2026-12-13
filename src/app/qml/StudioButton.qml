import QtQuick
import QtQuick.Controls

Button {
    id: control
    required property var theme
    property string variant: "default"  // default | accent | danger | ghost
    property bool pill: false
    property int fontSize: 12

    implicitHeight: 32
    leftPadding: 12
    rightPadding: 12
    hoverEnabled: true

    readonly property color bgBase: {
        if (variant === "accent") return theme.accentStrong
        if (variant === "danger") return theme.danger
        if (variant === "ghost") return "transparent"
        return theme.cardElevated
    }
    readonly property color bgHover: {
        if (variant === "accent") return "#3B82F6"
        if (variant === "danger") return "#FB7185"
        if (variant === "ghost") return theme.cardHover
        return theme.cardHover
    }
    readonly property color borderCol: {
        if (variant === "accent") return theme.accent
        if (variant === "danger") return theme.danger
        if (variant === "ghost") return control.hovered ? theme.border : "transparent"
        return control.hovered ? theme.accent : theme.border
    }

    contentItem: Text {
        text: control.text
        color: (variant === "accent" || variant === "danger") ? "#FFFFFF" : theme.textPrimary
        font.pixelSize: control.fontSize
        font.bold: variant === "accent" || variant === "danger"
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        opacity: control.enabled ? 1.0 : 0.45
    }

    background: Rectangle {
        implicitHeight: control.implicitHeight
        radius: control.pill ? height / 2 : theme.radiusControl
        color: control.down ? Qt.darker(control.bgHover, 1.1)
             : (control.hovered ? control.bgHover : control.bgBase)
        border.color: control.borderCol
        border.width: 1
        opacity: control.enabled ? 1.0 : 0.5

        Behavior on color { ColorAnimation { duration: 100 } }
        Behavior on border.color { ColorAnimation { duration: 100 } }
    }
}
