import QtQuick
import QtQuick.Layouts
import kapc.view

Dialog {
    id: dialog

    required property Call call

    readonly property Device device: call.ringing // Nothing while nobody rings.
    readonly property string others: call.alreadyIn.join(", ")

    title: qsTr("%1 is calling").arg(device?.name ?? "")
    explanation: (others ? qsTr("Also in the call: %1.").arg(others) + " " : "")
               + qsTr("You join muted, and hear everyone.")
    iconName: device?.iconName ?? "laptop"
    shown: device !== null
    onRefused: call.answer(false)

    buttons: [
        ActionButton {
            Layout.fillWidth: true
            text: qsTr("Decline")
            onTriggered: dialog.refused()
        },
        ActionButton {
            Layout.fillWidth: true
            text: qsTr("Join")
            kind: ActionButton.Primary
            enabled: dialog.isSettled
            onTriggered: dialog.call.answer(true)
        }
    ]
}
