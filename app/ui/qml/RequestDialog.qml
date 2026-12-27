import QtQuick
import kapc.view

Dialog {
    id: dialog

    required property Program program

    readonly property Device device: program.asking // Nothing while nobody asks.
    readonly property int question: device?.question ?? Device.Nothing

    title: (question === Device.Screen ? qsTr("Allow %1 to see this screen?")
          : question === Device.Input ? qsTr("Allow %1 to use the mouse and keyboard?")
          : qsTr("Allow %1 to use this device?")).arg(device?.name ?? "")
    explanation: question === Device.Screen ? qsTr("It can also hear what plays here. This holds from now on, until you switch it off in its settings.")
               : question === Device.Input ? qsTr("It can do everything here that you can. This holds from now on, until you switch it off in its settings.")
               : qsTr("It can do what is switched on in its settings, until you end the session.")
    visible: device !== null
    onRefused: program.answer(false)

    buttons: [
        ActionButton {
            text: qsTr("Decline")
            onTriggered: dialog.refused()
        },
        ActionButton {
            text: qsTr("Allow")
            kind: ActionButton.Primary
            onTriggered: dialog.program.answer(true)
        }
    ]
}
