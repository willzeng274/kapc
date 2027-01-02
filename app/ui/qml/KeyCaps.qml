import QtQuick

// A shortcut, with each key drawn as one.
Row {
    id: caps

    property string shortcut

    spacing: 4

    Repeater {
        model: caps.shortcut.match(/[⌃⌥⇧⌘]|[^⌃⌥⇧⌘+]+/g) ?? []

        Rectangle {
            required property string modelData

            width: Math.max(height, key.implicitWidth + 10)
            height: 20
            radius: Theme.radius.small
            color: Theme.color.hover
            border.color: Theme.color.borderStrong
            Words {
                id: key
                anchors.centerIn: parent
                text: parent.modelData
                font.pixelSize: Theme.font.small
            }
        }
    }
}
