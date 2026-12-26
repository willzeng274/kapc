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
    visible: device !== null
    onOpened: startTyping()
    onStageChanged: startTyping()

    // It opens before there is a code to ask for, but not always long before.
    function startTyping() {
        typed.clear();
        if (stage === Device.TypeCode)
            typed.forceActiveFocus();
    }
    onRefused: device.cancelPairing()

    Words {
        visible: dialog.stage === Device.ShowCode
        // Three and three are easier to read than six.
        text: (dialog.device?.code ?? "").replace(/^(...)/, "$1 ")
        font.pixelSize: Theme.font.code
        font.weight: Font.Medium
        Accessible.name: qsTr("Pairing code %1").arg(dialog.device?.code ?? "")
    }
    Field {
        id: typed

        readonly property int digits: 6
        readonly property bool isComplete: text.length === digits

        Layout.fillWidth: true
        visible: dialog.stage === Device.TypeCode
        name: qsTr("Pairing code")
        placeholderText: qsTr("%1-digit code").arg(digits)
        inputMethodHints: Qt.ImhDigitsOnly
        // Copied codes can come with a space.
        onTextChanged: {
            const clean = text.replace(/[^0-9]/g, "").slice(0, digits);
            if (clean !== text)
                text = clean;
        }
        onAccepted: enter.triggered()
    }

    buttons: [
        ActionButton {
            text: qsTr("Cancel")
            onTriggered: dialog.refused()
        },
        ActionButton {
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
            visible: dialog.stage === Device.ShowCode
            kind: ActionButton.Primary
            text: qsTr("Approve")
            onTriggered: dialog.device.approve()
        }
    ]
}
