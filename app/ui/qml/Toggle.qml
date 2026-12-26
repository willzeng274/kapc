import QtQuick
import QtQuick.Controls.Basic

// Shows on and asks for the other. It only moves once that has happened.
AbstractButton {
    id: toggle

    required property string name
    required property bool on
    property string hint

    signal asked(bool on)

    implicitWidth: 36
    implicitHeight: 20
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.CheckBox
    Accessible.name: name
    Accessible.description: hint
    Accessible.checkable: true
    Accessible.checked: on

    onClicked: asked(!on)

    Hint {
        over: toggle
        text: toggle.hint
        visible: text && (toggle.hovered || toggle.visualFocus)
    }

    background: Rectangle {
        radius: height / 2
        color: toggle.on ? Theme.color.accent : Theme.color.elevated
        border.width: toggle.visualFocus ? 2 : toggle.on ? 0 : 1
        border.color: toggle.visualFocus ? Theme.color.live : Theme.color.borderStrong
        Behavior on color {
            ColorAnimation { duration: Theme.time.fast }
        }

        Rectangle {
            readonly property int gap: 2

            x: toggle.on ? parent.width - width - gap : gap
            anchors.verticalCenter: parent.verticalCenter
            width: parent.height - 2 * gap
            height: width
            radius: width / 2
            color: Theme.color.text
            Behavior on x {
                NumberAnimation { duration: Theme.time.fast; easing.type: Easing.OutCubic }
            }
        }
    }
}
