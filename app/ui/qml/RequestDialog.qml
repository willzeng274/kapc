import QtQuick
import QtQuick.Layouts
import kapc.view

Dialog {
    id: dialog

    required property Program program

    readonly property Device device: program.asking // Nothing while nobody asks.
    readonly property int question: device?.question ?? Device.Nothing

    title: (question === Device.Screen ? qsTr("Allow %1 to see this screen?")
          : question === Device.Input ? qsTr("Allow %1 to use the mouse and keyboard?")
          : question === Device.Share ? qsTr("Allow %1 to share this device?")
          : question === Device.Shell ? qsTr("Allow %1 to run commands?")
          : question === Device.Port ? qsTr("Allow %1 to open a port?")
          : qsTr("Allow %1 to use this device?")).arg(device?.name ?? "")
    explanation: question === Device.Screen ? qsTr("It can also hear what plays here. This holds from now on, until you switch it off in its settings.")
               : question === Device.Input ? qsTr("It can do everything here that you can. This holds from now on, until you switch it off in its settings.")
               : question === Device.Port ? qsTr("Programs on this computer can then reach something on its computer at localhost:%1. This holds for this port from now on, until you remove it in its settings.\n\nWhat for:\n%2").arg(device?.wantedPort ?? 0).arg(device?.wantedPortFor ?? "")
               : question === Device.Shell ? qsTr("Commands can read, change and delete everything that you can, and nothing of it shows on the screen. This holds from now on, until you switch it off in its settings.\n\nThe first one:\n%1").arg(device?.wantedCommand ?? "")
               : question === Device.Share ? qsTr("Others can then do as much here as it may itself. Each of them shows up in your devices.")
               : qsTr("It can do what is switched on in its settings, until you end the session.")
    iconName: device?.iconName ?? "laptop"
    shown: device !== null
    onRefused: program.answer(false)

    buttons: [
        ActionButton {
            Layout.fillWidth: true
            text: qsTr("Decline")
            onTriggered: dialog.refused()
        },
        ActionButton {
            Layout.fillWidth: true
            text: qsTr("Allow")
            kind: ActionButton.Primary
            enabled: dialog.isSettled
            onTriggered: dialog.program.answer(true)
        }
    ]
}
