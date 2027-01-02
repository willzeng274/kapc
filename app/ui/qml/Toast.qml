import QtQuick
import QtQuick.Layouts
import kapc.view

// What just happened, for as long as it takes to read. It stays while the mouse is over it. What a
// shortcut does is smaller, because it lies on the screen that someone just began to use.
Rectangle {
    id: toast

    required property Program program
    required property Device talksWith // What it writes can be seen already.

    readonly property bool isShown: program.message !== ""
                                    && (program.messageFrom === null || program.messageFrom !== talksWith)
                                    && (hasRoom || !isHint)
    readonly property bool isProblem: program.messageKind === Program.Problem
    readonly property int widest: 460
    property bool isHint: false
    required property bool hasRoom // Without lying on something else.

    signal openAsked(Device device)

    // Stays readable while it goes away.
    function follow() {
        if (!program.message)
            return;
        label.text = program.message;
        isHint = program.messageKeys !== "";
        if (isHint)
            keys.shortcut = program.messageKeys;
        icon.name = isProblem ? "alert" : program.messageKind === Program.File ? "file"
                  : program.messageKind === Program.Talk ? "chat" : "info";
        icon.color = isProblem ? Theme.color.busy : Theme.color.secondary;
        open.visible = program.messageFrom !== null;
        reading.restart();
    }
    Component.onCompleted: follow()
    Connections {
        target: toast.program
        function onMessageChanged() {
            toast.follow();
        }
    }
    Timer {
        id: reading
        interval: toast.isProblem ? 8000 : 5000
        running: toast.program.message !== "" && !hover.hovered
        onTriggered: toast.program.dismiss()
    }

    width: Math.min(widest, parent.width - 2 * Theme.size.gutter, row.implicitWidth + row.anchors.leftMargin + row.anchors.rightMargin)
    height: isHint ? 36 : row.implicitHeight + 16
    radius: isHint ? height / 2 : Theme.radius.large
    color: isHint ? Theme.color.floating : Theme.color.elevated
    border.color: isHint ? Theme.color.borderQuiet : Theme.color.borderStrong
    opacity: isShown ? 1 : 0
    visible: opacity > 0
    enabled: isShown
    Behavior on opacity {
        NumberAnimation { duration: Theme.time.medium }
    }
    transform: Translate {
        y: toast.isShown ? 0 : 8
        Behavior on y {
            NumberAnimation { duration: Theme.time.medium; easing.type: Easing.OutCubic }
        }
    }

    HoverHandler {
        id: hover
    }
    RowLayout {
        id: row
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: toast.isHint ? 14 : 8
        spacing: 10

        Icon {
            id: icon
            visible: !toast.isHint
            name: "info"
        }
        KeyCaps {
            id: keys
            visible: toast.isHint
        }
        Words {
            id: label
            Layout.fillWidth: true
            Layout.topMargin: 6
            Layout.bottomMargin: 6
            wrapMode: Text.Wrap
            maximumLineCount: 6
            Accessible.role: Accessible.AlertMessage
            Accessible.name: toast.isHint ? keys.shortcut + " " + text : text
        }
        ActionButton {
            id: open
            small: true
            text: qsTr("Open")
            onTriggered: {
                toast.openAsked(toast.program.messageFrom);
                toast.program.dismiss();
            }
        }
        IconButton {
            visible: !toast.isHint
            iconName: "close"
            hint: qsTr("Dismiss")
            showsHint: false
            onTriggered: toast.program.dismiss()
        }
    }
}
