import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Something that has to be answered first. Esc is always the careful answer. Return is
// only used where someone is typing, because these can appear while they type elsewhere.
Popup {
    id: dialog

    required property string title
    property string explanation
    property bool hasContent: content.children.length > 0
    default property alias content: content.data
    property alias buttons: buttons.data

    signal refused

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(Theme.size.dialog, parent.width - 2 * Theme.size.gutter)
    padding: Theme.size.dialogPadding
    modal: true
    focus: true
    closePolicy: Popup.NoAutoClose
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

    background: Rectangle {
        radius: Theme.radius.huge
        color: Theme.color.card
        border.color: Theme.color.border
    }
    contentItem: ColumnLayout {
        spacing: 0
        focus: true
        Keys.onEscapePressed: dialog.refused()

        Words {
            Layout.fillWidth: true
            text: dialog.title
            font.pixelSize: Theme.font.heading
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Words {
            Layout.fillWidth: true
            Layout.topMargin: 8
            visible: text
            text: dialog.explanation
            color: Theme.color.secondary
            font.pixelSize: Theme.font.title
            lineHeight: 1.25
            wrapMode: Text.Wrap
        }
        ColumnLayout {
            id: content
            Layout.fillWidth: true
            Layout.topMargin: 20
            visible: dialog.hasContent
            spacing: Theme.size.gutter
        }
        Row {
            id: buttons
            Layout.alignment: Qt.AlignRight
            Layout.topMargin: Theme.size.dialogPadding
            spacing: 8
        }
    }
}
