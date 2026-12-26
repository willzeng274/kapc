import QtQuick
import kapc.view

Dialog {
    id: dialog

    required property Device device // Nothing while nobody asks.

    title: qsTr("Allow %1 to use this device?").arg(device?.name ?? "")
    explanation: qsTr("It can see the screen, hear the sound, share the clipboard and use the keyboard and pointer until you end the session.")
    visible: device !== null
    onRefused: device.allow(false)

    buttons: [
        ActionButton {
            text: qsTr("Decline")
            onTriggered: dialog.refused()
        },
        ActionButton {
            text: qsTr("Allow")
            kind: ActionButton.Primary
            onTriggered: dialog.device.allow(true)
        }
    ]
}
