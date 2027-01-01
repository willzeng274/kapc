import QtQuick
import QtQuick.Controls.Basic
import kapc.ui

// Something that has to be answered first. Esc is always the careful answer. Return is
// only used where someone is typing, because these can appear while they type elsewhere.
//
// Whoever works in another program goes on there. Then it is in a small window of its own above
// theirs, which does not take the keyboard, and a click that was on its way does not answer it.
Item {
    id: dialog

    enum Place { Nowhere, Inside, Above }

    required property string title
    property string explanation
    property string iconName
    property bool shown: false
    // Not for what has to be typed.
    property bool floats: true
    property alias hasContent: card.hasContent
    default property alias content: card.content
    property alias buttons: card.buttons

    property int place: Dialog.Nowhere
    readonly property bool isSettled: place === Dialog.Inside || !settling.running

    signal refused
    signal opened

    onShownChanged: {
        place = !shown ? Dialog.Nowhere : floats && !Window.window.active ? Dialog.Above : Dialog.Inside;
    }
    onTitleChanged: settling.restart()
    onPlaceChanged: settling.restart()

    Timer {
        id: settling
        interval: 500
    }
    Connections {
        target: dialog.Window.window
        function onActiveChanged() {
            if (target.active && dialog.place === Dialog.Above)
                dialog.place = Dialog.Inside;
        }
    }

    DialogCard {
        id: card
        parent: dialog.place === Dialog.Above ? above.contentItem : inside.contentItem
        width: parent?.width ?? 0
        title: dialog.title
        explanation: dialog.explanation
        iconName: dialog.iconName
    }

    Popup {
        id: inside

        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(Theme.size.dialog, parent.width - 2 * Theme.size.gutter)
        padding: 0
        visible: dialog.place === Dialog.Inside
        modal: true
        focus: true
        closePolicy: Popup.NoAutoClose
        onOpened: dialog.opened()
        Overlay.modal: Rectangle {
            color: Theme.color.dimMore
        }

        // It goes away at once, because by then there is nothing left to show in it.
        enter: Transition {
            NumberAnimation {
                property: "opacity"; from: 0; to: 1
                duration: Theme.time.fast
            }
            NumberAnimation {
                property: "scale"; from: 0.97; to: 1
                duration: Theme.time.medium
                easing.type: Easing.OutCubic
            }
        }

        background: null
        contentItem: Item {
            implicitHeight: card.implicitHeight
            focus: true
            Keys.onEscapePressed: dialog.refused()
        }
    }
    FloatingWindow {
        id: above
        place: FloatingWindow.Corner
        floating: dialog.place === Dialog.Above
        width: Theme.size.dialog
        height: card.implicitHeight
    }
}
