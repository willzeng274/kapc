import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Where a message is written. It grows with the text, up to a few lines. Return sends,
// and Shift Return starts a new line.
InputFrame {
    id: composer

    property string whyNotFile

    readonly property int mostLines: 6
    readonly property string words: input.text.trim()

    signal fileAsked
    signal said(string text)

    function send() {
        if (words) {
            said(words);
            input.clear();
        }
    }

    Layout.fillWidth: true
    implicitHeight: row.implicitHeight + 6
    radius: Theme.radius.large
    focused: input.activeFocus
    hovered: hover.hovered

    HoverHandler {
        id: hover
    }
    RowLayout {
        id: row
        anchors.fill: parent
        anchors.margins: 3
        spacing: 2

        IconButton {
            Layout.alignment: Qt.AlignBottom
            iconName: "file"
            hint: qsTr("Send a file")
            whyNot: composer.whyNotFile
            onTriggered: composer.fileAsked()
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.minimumHeight: Theme.size.iconButton
            Layout.maximumHeight: metrics.height * composer.mostLines + input.topPadding + input.bottomPadding
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            TextArea {
                id: input

                topPadding: Math.floor((Theme.size.iconButton - metrics.height) / 2)
                bottomPadding: topPadding
                leftPadding: 4
                rightPadding: 4
                color: Theme.color.text
                placeholderText: qsTr("Message")
                placeholderTextColor: Theme.color.muted
                selectionColor: Theme.color.selection
                selectedTextColor: Theme.color.text
                font.pixelSize: Theme.font.body
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                selectByMouse: true
                background: null
                Accessible.name: qsTr("Write a message")

                FontMetrics {
                    id: metrics
                    font: input.font
                }

                // While a word is being composed, Return belongs to the keyboard's own list.
                Keys.onPressed: event => {
                    const isReturn = event.key === Qt.Key_Return || event.key === Qt.Key_Enter;
                    if (isReturn && !(event.modifiers & Qt.ShiftModifier) && !inputMethodComposing) {
                        event.accepted = true;
                        composer.send();
                    }
                }
            }
        }
        IconButton {
            Layout.alignment: Qt.AlignBottom
            iconName: "send"
            hint: qsTr("Send message")
            shortcut: qsTr("Return")
            selected: composer.words !== ""
            whyNot: composer.words ? "" : qsTr("Type a message first")
            onTriggered: composer.send()
        }
    }
}
