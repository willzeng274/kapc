import QtQuick
import QtQuick.Controls.Basic

// One of a few. choices are objects with a text and a value.
Rectangle {
    id: segments

    required property string name
    required property var choices
    required property var chosen

    signal asked(var value)

    implicitWidth: Math.max(Theme.size.column, row.implicitWidth + 4)
    implicitHeight: Theme.size.control
    radius: Theme.radius.medium
    color: Theme.color.input
    border.color: Theme.color.border

    Row {
        id: row
        anchors.fill: parent
        anchors.margins: 2
        spacing: 1

        Repeater {
            model: segments.choices

            AbstractButton {
                id: segment

                required property var modelData
                readonly property bool isChosen: modelData.value === segments.chosen

                width: (row.width - row.spacing * (segments.choices.length - 1)) / segments.choices.length
                height: row.height
                // All are as wide as the widest, so the row asks for that.
                implicitWidth: label.implicitWidth + 20
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus
                text: modelData.text
                Accessible.role: Accessible.RadioButton
                Accessible.name: segments.name + ": " + text
                Accessible.checkable: true
                Accessible.checked: isChosen
                onClicked: segments.asked(modelData.value)

                contentItem: Words {
                    Accessible.ignored: true // It is the name of all of it.
                    id: label
                    text: segment.text
                    color: segment.isChosen ? Theme.color.text : Theme.color.secondary
                    font.pixelSize: Theme.font.small
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: Theme.radius.medium - 2
                    color: segment.isChosen ? Theme.color.borderStrong
                         : segment.hovered ? Theme.color.pressed : "transparent"
                    border.color: Theme.color.accent
                    border.width: segment.visualFocus ? 2 : 0
                }
            }
        }
    }
}
