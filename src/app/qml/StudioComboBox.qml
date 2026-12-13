import QtQuick
import QtQuick.Controls

ComboBox {
    id: control
    required property var theme
    implicitHeight: 34
    hoverEnabled: true

    delegate: ItemDelegate {
        required property var modelData
        required property int index
        width: ListView.view ? ListView.view.width : control.width
        height: 32
        highlighted: control.highlightedIndex === index

        contentItem: Text {
            text: control.textRole ? modelData[control.textRole] : String(modelData)
            color: highlighted ? "#FFFFFF" : theme.textPrimary
            font.pixelSize: 12
            font.bold: control.currentIndex === index
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            leftPadding: 4
        }

        background: Rectangle {
            radius: 6
            color: highlighted ? theme.accentStrong
                 : (control.currentIndex === index ? theme.accentSoft : "transparent")
        }
    }

    indicator: Text {
        x: control.width - width - 10
        y: (control.height - height) / 2
        text: "▾"
        color: control.hovered || control.pressed ? theme.accent : theme.textMuted
        font.pixelSize: 12
    }

    contentItem: Text {
        leftPadding: 10
        rightPadding: 26
        text: control.displayText
        color: theme.textPrimary
        font.pixelSize: 12
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        color: control.hovered ? theme.cardHover : theme.cardElevated
        border.color: control.popup.visible || control.activeFocus ? theme.accent : theme.border
        border.width: 1
        radius: theme.radiusControl
        Behavior on color { ColorAnimation { duration: 100 } }
        Behavior on border.color { ColorAnimation { duration: 100 } }
    }

    popup: Popup {
        y: control.height + 4
        width: control.width
        implicitHeight: Math.min(contentItem.implicitHeight + 10, 260)
        padding: 5

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        background: Rectangle {
            color: theme.card
            border.color: theme.border
            border.width: 1
            radius: theme.radiusControl
        }
    }
}
