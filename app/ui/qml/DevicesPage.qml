import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import kapc.ui
import kapc.view

Item {
    id: page

    enum Panel { None, Add, Talk, Settings }

    required property Program program

    property int panel: DevicesPage.None
    readonly property real covered: panel === DevicesPage.None ? 0 : add.width
    property Device device: null // That the panel is about. Goes away with the device.

    signal sessionAsked

    function show(panel: int, device: Device) {
        page.device = device;
        page.panel = panel;
    }
    function toggleAdd() {
        show(panel === DevicesPage.Add ? DevicesPage.None : DevicesPage.Add, null);
    }

    onDeviceChanged: {
        if (!device && panel !== DevicesPage.Add)
            panel = DevicesPage.None;
    }

    Shortcut {
        sequence: "Esc"
        enabled: page.panel !== DevicesPage.None
        onActivated: page.panel = DevicesPage.None
    }

    Row {
        id: stopped
        anchors.horizontalCenter: parent.horizontalCenter
        y: 12
        visible: page.program.stopped || page.program.isActive
        spacing: Theme.size.gutter
        Words {
            anchors.verticalCenter: parent.verticalCenter
            text: page.program.stopped ? qsTr("Stopped. Nobody can use this computer.")
                                       : qsTr("Someone is using this computer.")
            color: page.program.stopped ? Theme.color.busy : Theme.color.secondary
        }
        ActionButton {
            visible: !page.program.stopped
            kind: ActionButton.Danger
            text: qsTr("Stop everyone")
            hint: qsTr("End every session, command and open port, and let nobody back in")
            onTriggered: page.program.stopped = true
        }
        ActionButton {
            visible: page.program.stopped
            text: qsTr("Allow again")
            hint: qsTr("Let your devices use this computer again")
            onTriggered: page.program.stopped = false
        }
    }

    Rectangle {
        width: Math.min(page.width - 56, 720)
        height: Math.min(list.contentHeight, page.height - y - 20 - blocked.height)
        anchors.horizontalCenter: parent.horizontalCenter
        y: stopped.visible ? stopped.y + stopped.height + 12 : 12
        visible: list.count > 0
        radius: Theme.radius.large
        color: Theme.color.card
        border.color: Theme.color.borderQuiet

        ListView {
            id: list
            anchors.fill: parent
            model: page.program.devices
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: Scroller {}

            section.property: "onlyUses"
            section.delegate: Item {
                required property string section

                readonly property bool isShown: section === "true"

                width: ListView.view.width
                height: isShown ? 38 : 0
                SectionTitle {
                    x: 14
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 6
                    visible: parent.isShown
                    text: qsTr("Agents and apps that use your devices")
                }
            }
            delegate: DeviceRow {
                id: row

                required property int index

                width: ListView.view.width
                last: index === ListView.view.count - 1
                call: page.program.call
                whyNotUse: page.program.inSession ? qsTr("Already in a session") : ""
                onTalkAsked: page.show(DevicesPage.Talk, device)
                onSettingsAsked: page.show(DevicesPage.Settings, device)
                onUseAsked: {
                    device.use();
                    page.sessionAsked();
                }
            }
        }
    }

    // Without this, all of them would just look offline.
    Loader {
        id: blocked
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 20
        anchors.horizontalCenter: parent.horizontalCenter
        active: page.visible && Window.visibility !== Window.Hidden
        sourceComponent: Row {
            Permissions {
                id: permissions
            }
            visible: !permissions.reachesNetwork
            spacing: Theme.size.gutter
            Words {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("macOS blocks the local network for kapc")
                color: Theme.color.busy
            }
            ActionButton {
                text: qsTr("Settings")
                hint: qsTr("Allow kapc under Local Network. If it is on already, turn it off and on again.")
                onTriggered: permissions.openNetworkSettings()
            }
        }
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height * 0.4 - height / 2
        visible: list.count === 0
        spacing: 6

        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 20
            height: 20
            name: "laptop"
            color: Theme.color.muted
        }
        Words {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("No devices yet")
            font.pixelSize: Theme.font.title
            font.weight: Font.Medium
        }
        Words {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Pair another computer to view and control its screen.")
            color: Theme.color.muted
            font.pixelSize: Theme.font.small
            bottomPadding: 8
        }
        ActionButton {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Add device")
            onTriggered: page.toggleAdd()
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.color.dim
        opacity: page.panel === DevicesPage.None ? 0 : 1
        visible: opacity > 0
        enabled: page.panel !== DevicesPage.None
        Behavior on opacity {
            NumberAnimation { duration: Theme.time.fast }
        }
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            onClicked: page.panel = DevicesPage.None
        }
    }

    AddPanel {
        id: add
        open: page.panel === DevicesPage.Add
        program: page.program
        onCloseAsked: page.panel = DevicesPage.None
    }
    Conversation {
        open: page.panel === DevicesPage.Talk
        device: page.device
        onCloseAsked: page.panel = DevicesPage.None
    }
    DevicePanel {
        program: page.program
        open: page.panel === DevicesPage.Settings
        device: page.device
        onCloseAsked: page.panel = DevicesPage.None
    }
}
