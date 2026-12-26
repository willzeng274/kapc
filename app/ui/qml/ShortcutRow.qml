import QtQuick
import kapc.ui
import kapc.view

// An action and its shortcut, which can be replaced by pressing another.
ListRow {
    id: row

    required property Preferences preferences
    required property int action

    InputFrame {
        implicitWidth: Theme.size.column
        implicitHeight: Theme.size.control
        focused: input.activeFocus
        hovered: mouse.containsMouse
        wrong: input.waiting && label.wasRefused

        Words {
            id: label

            property bool wasRefused: false

            anchors.centerIn: parent
            // The signs for the keys are drawn close together, so they get a thin space.
            text: !input.waiting ? row.preferences.shortcuts[row.action].replace(/([⌃⌥⇧⌘])/g, "$1\u2009")
                : wasRefused ? qsTr("Try another") : qsTr("Press keys")
            color: input.waiting ? Theme.color.secondary : Theme.color.text
        }
        ShortcutInput {
            id: input
            anchors.fill: parent
            preferences: row.preferences
            action: row.action
            activeFocusOnTab: true
            onRefused: label.wasRefused = true
            onWaitingChanged: label.wasRefused = false
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Shortcut for %1").arg(row.text)
            Accessible.description: label.text
            Accessible.onPressAction: input.wait()
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: input.wait()
        }
    }
}
