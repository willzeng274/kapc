import QtQuick
import QtQuick.Controls.Basic

// A button with a word. Works like IconButton.
Button {
    id: button

    enum Kind { Quiet, Primary, Live, Danger }

    property int kind: ActionButton.Quiet
    property bool small: false
    property string hint
    property string shortcut
    property string whyNot
    property bool showsHint: true
    readonly property string fullHint: whyNot || (shortcut ? hint + "   " + shortcut : hint)

    signal triggered

    implicitHeight: small ? 24 : Theme.size.control
    implicitWidth: Math.max(small ? 0 : 62, implicitContentWidth + (small ? 22 : 26))
    padding: 0
    hoverEnabled: true

    Accessible.name: text
    Accessible.description: fullHint

    onClicked: {
        if (!whyNot)
            triggered();
    }

    Hint {
        over: button
        text: button.fullHint
        visible: button.showsHint && text && (button.hovered || button.visualFocus)
    }

    contentItem: Words {
        Accessible.ignored: true // It is the name of all of it.
        text: button.text
        color: button.whyNot ? Theme.color.secondary
             : button.kind === ActionButton.Primary ? Theme.color.accentText
             : button.kind === ActionButton.Live ? Theme.color.live
             : button.kind === ActionButton.Danger ? Theme.color.danger : Theme.color.text
        font.pixelSize: button.small ? Theme.font.small : Theme.font.body
        font.weight: Font.Medium
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        radius: button.small ? height / 2 : Theme.radius.medium
        color: button.whyNot ? Theme.color.raised
             : button.kind === ActionButton.Primary
               ? (button.down ? Theme.color.accentPressed
                  : button.hovered ? Theme.color.accentHover : Theme.color.accent)
             : button.kind === ActionButton.Live ? Theme.color.liveWash
             : !button.hovered ? "transparent"
             : button.kind === ActionButton.Danger ? Theme.color.dangerWash : Theme.color.hover
        border.width: button.visualFocus ? 2 : 1
        border.color: button.visualFocus ? Theme.color.accent
                    : button.whyNot || button.kind === ActionButton.Quiet ? Theme.color.border
                    : button.kind === ActionButton.Danger ? Theme.color.dangerBorder : "transparent"
        Behavior on color {
            ColorAnimation { duration: Theme.time.fast }
        }
    }
}
