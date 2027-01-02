import QtQuick
import QtQuick.Layouts

// In place of the screen of a device, while there is none to see. Every stage looks the same, so
// that nothing jumps when one follows another.
Rectangle {
    id: card

    required property string iconName
    required property string title
    required property string text
    property bool isBusy: false
    default property alias buttons: buttons.data

    readonly property real room: width - 2 * Theme.size.dialogPadding

    implicitWidth: 300
    height: all.height + 2 * Theme.size.dialogPadding
    radius: Theme.radius.huge
    color: Theme.color.card
    border.color: Theme.color.border

    Column {
        id: all
        x: Theme.size.dialogPadding
        y: Theme.size.dialogPadding
        width: card.room

        DeviceTile {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 52
            height: 52
            iconName: card.iconName
        }
        Words {
            width: parent.width
            topPadding: 14
            bottomPadding: 6
            text: card.title
            font.pixelSize: Theme.font.heading
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
        }
        Row {
            readonly property real wheel: card.isBusy ? turning.width + spacing : 0

            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 7
            Spinner {
                id: turning
                anchors.verticalCenter: parent.verticalCenter
                visible: card.isBusy
            }
            Words {
                width: Math.min(implicitWidth, card.room - parent.wheel)
                text: card.text
                color: Theme.color.secondary
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
            }
        }
        Item {
            width: 1
            height: 20
        }
        RowLayout {
            id: buttons
            width: parent.width
            spacing: 8
        }
    }
}
