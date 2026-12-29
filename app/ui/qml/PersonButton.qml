import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Someone in a call. The ring is there while they speak.
AbstractButton {
    id: button

    required property bool muted
    required property bool speaks
    required property string hint
    property string whyNot
    property bool showsHint: false // The bar does that.
    readonly property string fullHint: whyNot || hint

    signal triggered

    implicitWidth: content.implicitWidth + 18
    implicitHeight: Theme.size.iconButton
    hoverEnabled: true
    Accessible.name: hint
    Accessible.description: whyNot
    onClicked: {
        if (!whyNot)
            triggered();
    }

    background: Rectangle {
        radius: height / 2
        color: button.hovered && !button.whyNot ? Theme.color.hover : "transparent"
        border.width: button.speaks ? 1.5 : 0
        border.color: Theme.color.live
    }
    contentItem: Item {
        RowLayout {
            id: content
            anchors.centerIn: parent
            spacing: 5
            Icon {
                Layout.preferredWidth: 15
                Layout.preferredHeight: 15
                name: button.muted ? "microphoneOff" : "microphone"
                color: button.muted ? Theme.color.danger : button.speaks ? Theme.color.text : Theme.color.secondary
            }
            Words {
                Layout.maximumWidth: 130
                Accessible.ignored: true // It is in the name of all of it.
                text: button.text
                color: button.speaks ? Theme.color.text : button.muted ? Theme.color.muted : Theme.color.secondary
                font.pixelSize: Theme.font.small
            }
        }
    }
}
