import QtQuick
import QtQuick.Controls.Basic

// A number that goes up and down, or can be typed.
SpinBox {
    id: stepper

    required property string name
    required property int chosen

    signal asked(int value)

    implicitWidth: Theme.size.column
    implicitHeight: Theme.size.control
    editable: true
    font.pixelSize: Theme.font.small
    hoverEnabled: true
    Accessible.name: name

    // As in Choice.
    Component.onCompleted: value = chosen
    onChosenChanged: value = chosen
    onValueModified: asked(value)

    contentItem: TextInput {
        text: stepper.displayText
        font: stepper.font
        color: Theme.color.text
        selectionColor: Theme.color.selection
        horizontalAlignment: Qt.AlignHCenter
        verticalAlignment: Qt.AlignVCenter
        validator: stepper.validator
        inputMethodHints: Qt.ImhDigitsOnly
        selectByMouse: true
    }

    component End: Rectangle {
        property alias iconName: icon.name
        property bool works
        property bool isOver

        implicitWidth: 24
        height: stepper.height
        radius: Theme.radius.medium
        color: isOver && works ? Theme.color.hover : "transparent"

        Icon {
            id: icon
            anchors.centerIn: parent
            width: 10
            height: 10
            color: parent.works ? Theme.color.secondary : Theme.color.disabled
        }
    }
    up.indicator: End {
        x: stepper.width - width
        iconName: "plus"
        works: stepper.value < stepper.to
        isOver: stepper.up.hovered
    }
    down.indicator: End {
        iconName: "minus"
        works: stepper.value > stepper.from
        isOver: stepper.down.hovered
    }
    background: InputFrame {
        focused: stepper.activeFocus
        hovered: stepper.hovered
    }
}
