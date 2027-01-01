import QtQuick
import QtQuick.Layouts
import kapc.ui

// A small bar above all other windows, that never takes the keyboard from any of them.
// It can be dragged where nothing else is.
FloatingWindow {
    id: bar

    required property color dotColor
    required property string dotName
    required property string text
    property color textColor: Theme.color.secondary
    readonly property alias isHovered: hover.hovered
    default property alias buttons: buttons.data

    width: row.implicitWidth + 20
    height: 40

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: hover.hovered ? Theme.color.floating : Theme.color.floatingQuiet
        border.color: Theme.color.borderQuiet
        Behavior on color {
            ColorAnimation { duration: Theme.time.fast }
        }

        HoverHandler {
            id: hover
        }
        MouseArea {
            anchors.fill: parent
            onPressed: bar.startMove()
        }
        RowLayout {
            id: row
            anchors.centerIn: parent
            spacing: 4
            Dot {
                Layout.leftMargin: 2
                Layout.rightMargin: 3
                name: bar.dotName
                color: bar.dotColor
            }
            Words {
                Layout.rightMargin: 6
                Layout.maximumWidth: 260
                text: bar.text
                color: bar.textColor
                font.pixelSize: Theme.font.small
            }
            RowLayout {
                id: buttons
                spacing: 4
            }
        }
    }

    readonly property var withHints: Array.from(buttons.children).filter(each => each.fullHint !== undefined)
    Component.onCompleted: withHints.forEach(button => button.showsHint = false)
    BarHint {
        bar: bar
        over: bar.floating ? bar.withHints.find(button => button.hovered && button.visible && !button.down) ?? null : null
    }
}
