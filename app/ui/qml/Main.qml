import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import kapc.ui
import kapc.view

MainWindow {
    id: window

    enum Page { Devices, Session, Settings }

    required property Program program
    required property Updates updates
    property int page: Main.Devices

    // By the system or with ⌘Q. Refusing would keep the whole computer from restarting.
    property bool isQuitting: false
    readonly property bool isFullScreen: visibility === Window.FullScreen
    readonly property bool hasTitle: page !== Main.Session && !isFullScreen

    width: 980
    height: 640
    // A third of a laptop screen, as programs that arrange windows make them.
    minimumWidth: 480
    minimumHeight: 400
    color: Theme.color.canvas
    title: "kapc"
    // They would lie on the screen of the other computer. With the mouse on our bar, they are back.
    hasButtons: page !== Main.Session || !session.isShown || viewerBar.isHovered

    readonly property Device talksWith: page === Main.Session && session.showsTalk ? program.used
                                      : page === Main.Devices && devices.panel === DevicesPage.Talk ? devices.device
                                      : null

    function talkWith(device: Device) {
        if (page === Main.Session && device === program.used) {
            session.showsTalk = true;
        } else {
            page = Main.Devices;
            devices.show(DevicesPage.Talk, device);
        }
        bringUp();
    }
    function toggleSettings() {
        page = page === Main.Settings ? Main.Devices : Main.Settings;
    }
    function toggleFullScreen() {
        if (isFullScreen)
            showNormal();
        else
            showFullScreen();
    }
    function bringUp() {
        show();
        raise();
        requestActivate();
    }

    onClosing: close => {
        const whyNot = isQuitting ? "" : program.whyNotClose();
        close.accepted = whyNot === "";
        if (whyNot)
            program.say(whyNot);
        else if (!program.preferences.background)
            Qt.quit();
    }

    Shortcut {
        sequence: "Ctrl+,"
        enabled: window.page !== Main.Session
        onActivated: window.toggleSettings()
    }
    Shortcut {
        sequence: "Ctrl+N"
        enabled: window.page === Main.Devices
        onActivated: devices.toggleAdd()
    }

    Connections {
        target: window.program

        function onChanged() {
            if (!window.program.used && window.page === Main.Session) {
                if (window.isFullScreen)
                    window.showNormal();
                window.page = Main.Devices;
            }
            // Someone has to see these.
            if (window.program.asking || window.program.pairing)
                window.bringUp();
        }
        function onFullScreenAsked() {
            if (window.page === Main.Session)
                window.toggleFullScreen();
        }
        function onTalkAsked() {
            if (window.program.used) {
                window.page = Main.Session;
                session.showsTalk = !session.showsTalk;
            }
            window.bringUp();
        }
        function onStreamAsked() {
            if (window.program.used) {
                window.page = Main.Session;
                session.showsStream = !session.showsStream;
                window.bringUp();
            }
        }
    }

    Item {
        id: titleBar

        width: parent.width
        height: window.hasTitle ? 34 : 0
        visible: window.hasTitle

        MouseArea {
            anchors.fill: parent
            onPressed: window.startSystemMove()
            onDoubleClicked: {
                if (window.visibility === Window.Maximized)
                    window.showNormal();
                else
                    window.showMaximized();
            }
        }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: window.titleInset
            anchors.rightMargin: 10
            spacing: 6
            Words {
                Layout.fillWidth: true
                text: window.page === Main.Settings ? qsTr("Settings") : qsTr("Devices")
                font.pixelSize: Theme.font.title
                font.weight: Font.DemiBold
            }
            ActionButton {
                visible: window.updates.ready && window.page !== Main.Settings
                small: true
                text: qsTr("Restart to update")
                hint: qsTr("A new version is ready")
                whyNot: window.program.inSession || window.program.call.isIn ? qsTr("End the session or call first") : ""
                onTriggered: window.updates.restart()
            }
            IconButton {
                visible: window.page === Main.Devices
                iconName: "plus"
                hint: qsTr("Add a device")
                shortcut: window.nameOf("Ctrl+N")
                onTriggered: devices.toggleAdd()
            }
            IconButton {
                iconName: "gear"
                hint: window.page === Main.Settings ? qsTr("Close settings") : qsTr("Settings")
                shortcut: window.nameOf("Ctrl+,")
                selected: window.page === Main.Settings
                onTriggered: window.toggleSettings()
            }
        }
    }

    Item {
        anchors.top: titleBar.bottom
        anchors.bottom: parent.bottom
        width: parent.width

        DevicesPage {
            id: devices
            anchors.fill: parent
            visible: window.page === Main.Devices
            program: window.program
            onSessionAsked: window.page = Main.Session
        }
        SessionPage {
            id: session
            anchors.fill: parent
            visible: window.page === Main.Session
            program: window.program
            onPictureSizeChanged: {
                if (visible)
                    window.fit(pictureSize);
            }
        }
        Loader {
            anchors.fill: parent
            active: window.page === Main.Settings
            sourceComponent: SettingsPage {
                program: window.program
                preferences: window.program.preferences
                updates: window.updates
            }
        }
    }

    Toast {
        // Above the bar of a session, and beside an open panel if that leaves enough room.
        readonly property real covered: window.page === Main.Session ? session.covered : devices.covered
        readonly property real free: parent.width - covered

        x: Math.round(((free > width + 2 * Theme.size.gutter ? free : parent.width) - width) / 2)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 62
        program: window.program
        talksWith: window.talksWith
        onOpenAsked: device => window.talkWith(device)
    }
    PairingDialog {
        device: window.program.pairing
    }
    RequestDialog {
        program: window.program
    }
    RingDialog {
        call: window.program.call
    }
    CallBar {
        program: window.program
        row: viewerBar.floating ? 1 : 0
        onAddAsked: {
            window.page = Main.Devices;
            window.bringUp();
        }
    }
    Connections {
        target: window.program.call

        property bool rang: false

        function onChanged() {
            const rings = window.program.call.ringing !== null;
            if (rings && !rang)
                window.bringUp();
            rang = rings;
        }
    }

    ViewerBar {
        id: viewerBar
        follows: window
        program: window.program
        isFullScreen: window.isFullScreen
        isKeyboardKept: window.isKeyboardKept
        showsTalk: session.showsTalk
        showsStream: session.showsStream
    }
    Instantiator {
        model: window.program.users
        HostBar {
            program: window.program
            onTalkAsked: {
                window.page = Main.Devices;
                devices.show(DevicesPage.Talk, device);
                window.bringUp();
            }
        }
    }
    Instantiator {
        model: window.program.users
        ProgramPointer {}
    }
}
