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
    // What is wrong, if anything. In a line of its own, so that all of it can be read and no button
    // moves.
    property string note
    readonly property real noteRoom: note ? noteBox.height + gap : 0
    readonly property int gap: 6
    readonly property int barHeight: 40
    readonly property alias isHovered: hover.hovered
    default property alias buttons: buttons.data

    width: Math.ceil(Math.max(row.implicitWidth + 20, note ? noteBox.width : 0))
    height: barHeight + noteRoom

    Rectangle {
        id: noteBox
        anchors.horizontalCenter: parent.horizontalCenter
        visible: bar.note !== ""
        width: noteText.width + 24
        height: noteText.height + 12
        radius: Theme.radius.large
        color: Theme.color.floating
        border.color: Theme.color.borderQuiet
        Words {
            id: noteText
            anchors.centerIn: parent
            width: Math.ceil(Math.min(implicitWidth, Theme.size.dialog))
            text: bar.note
            color: Theme.color.busy
            font.pixelSize: Theme.font.small
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
        }
    }
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        width: row.implicitWidth + 20
        height: bar.barHeight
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
                Layout.maximumWidth: 320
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
