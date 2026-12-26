import QtQuick
import QtQuick.Controls.Basic

TextField {
    id: field

    required property string name

    implicitHeight: Theme.size.control
    leftPadding: 10
    rightPadding: 10
    verticalAlignment: TextInput.AlignVCenter
    color: Theme.color.text
    placeholderTextColor: Theme.color.muted
    selectionColor: Theme.color.selection
    selectedTextColor: Theme.color.text
    font.pixelSize: Theme.font.body
    selectByMouse: true
    hoverEnabled: true
    Accessible.name: name

    background: InputFrame {
        focused: field.activeFocus
        hovered: field.hovered
    }
}
