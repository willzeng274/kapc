import QtQuick
import QtQuick.Layouts
import kapc.ui
import kapc.view

// An action and its shortcut, which can be replaced by pressing another.
FormRow {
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
            text: !input.waiting ? row.preferences.shortcuts[row.action]
                : wasRefused ? qsTr("Try another") : qsTr("Press keys")
            color: Theme.color.secondary
            font.family: Theme.font.mono
            font.pixelSize: Theme.font.small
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
