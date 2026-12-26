import QtQuick
import QtQuick.Controls.Basic

// Always has a hint, because a drawing alone does not explain itself. While whyNot says
// something it does nothing, and the hint tells that.
Button {
    id: button

    required property string iconName
    required property string hint
    property string shortcut
    property string whyNot
    property bool selected: false
    // Where hints cannot be shown in the same window, something else shows them.
    property bool showsHint: true
    readonly property string fullHint: whyNot || (shortcut ? hint + "   " + shortcut : hint)

    signal triggered

    implicitWidth: Theme.size.iconButton
    implicitHeight: Theme.size.iconButton
    padding: 0
    hoverEnabled: true

    Accessible.name: hint
    Accessible.description: whyNot || shortcut
    Accessible.checkable: selected
    Accessible.checked: selected

    onClicked: {
        if (!whyNot)
            triggered();
    }

    Hint {
        over: button
        text: button.fullHint
        visible: button.showsHint && (button.hovered || button.visualFocus)
    }

    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            width: 15
            height: 15
            name: button.iconName
            color: button.whyNot ? Theme.color.muted : button.selected ? Theme.color.live
                 : button.hovered || button.visualFocus ? Theme.color.text : Theme.color.secondary
        }
    }
    background: Rectangle {
        radius: Theme.radius.medium
        color: button.selected ? Theme.color.liveWash
             : button.hovered && !button.whyNot ? Theme.color.hover : "transparent"
        border.color: Theme.color.accent
        border.width: button.visualFocus ? 2 : 0
    }
}
