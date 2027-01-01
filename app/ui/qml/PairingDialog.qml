import QtQuick
import QtQuick.Layouts
import kapc.view

Dialog {
    id: dialog

    required property Device device // Nothing while nobody pairs.

    readonly property int stage: device ? device.pairing : Device.None

    title: qsTr("Pair with %1").arg(device?.name || qsTr("a device"))
    explanation: stage === Device.TypeCode ? qsTr("Enter the code shown on the other device.")
               : stage === Device.ShowCode ? qsTr("Enter this code on the other device, then approve it here.")
               : stage === Device.Waiting ? qsTr("Waiting for approval on the other device…")
               : qsTr("Connecting…")
    hasContent: stage === Device.TypeCode || stage === Device.ShowCode
    iconName: device?.iconName ?? "laptop"
    shown: device !== null
    floats: stage !== Device.TypeCode
    onOpened: startTyping()
    onStageChanged: typed.clear()

    // It opens before there is a code to ask for, but not always long before. What cannot be seen
    // yet does not get the keyboard, so both have to have happened.
    function startTyping() {
        if (typed.visible)
            typed.forceActiveFocus();
    }
    onRefused: device.cancelPairing()

    CodeCells {
        Layout.fillWidth: true
        visible: dialog.stage === Device.ShowCode
        code: dialog.device?.code ?? ""
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("Pairing code %1").arg(code)
    }
    CodeField {
        id: typed
        Layout.fillWidth: true
        visible: dialog.stage === Device.TypeCode
        name: qsTr("Pairing code")
        onVisibleChanged: dialog.startTyping()
        onAccepted: enter.triggered()
    }

    buttons: [
        ActionButton {
            Layout.fillWidth: true
            text: qsTr("Cancel")
            onTriggered: dialog.refused()
        },
        ActionButton {
            Layout.fillWidth: true
            id: enter
            visible: dialog.stage === Device.TypeCode
            kind: ActionButton.Primary
            text: qsTr("Pair")
            whyNot: typed.isComplete ? "" : qsTr("Enter all %1 digits").arg(typed.digits)
            onTriggered: {
                if (!whyNot)
                    dialog.device.enter(typed.text);
            }
        },
        ActionButton {
            Layout.fillWidth: true
            visible: dialog.stage === Device.ShowCode
            kind: ActionButton.Primary
            text: qsTr("Approve")
            enabled: dialog.isSettled
            onTriggered: dialog.device.approve()
        }
    ]
}
