import QtQuick
import QtQuick.Layouts

// What a Dialog shows, wherever that is.
Rectangle {
    id: card

    property string title
    property string explanation
    property bool hasContent: content.children.length > 0
    default property alias content: content.data
    property alias buttons: buttons.data

    implicitHeight: all.implicitHeight + 2 * Theme.size.dialogPadding
    radius: Theme.radius.huge
    color: Theme.color.card
    border.color: Theme.color.border

    ColumnLayout {
        id: all
        anchors.fill: parent
        anchors.margins: Theme.size.dialogPadding
        spacing: 0

        Words {
            Layout.fillWidth: true
            text: card.title
            font.pixelSize: Theme.font.heading
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Words {
            Layout.fillWidth: true
            Layout.topMargin: 8
            visible: text
            text: card.explanation
            color: Theme.color.secondary
            font.pixelSize: Theme.font.title
            lineHeight: 1.25
            wrapMode: Text.Wrap
        }
        ColumnLayout {
            id: content
            Layout.fillWidth: true
            Layout.topMargin: 20
            visible: card.hasContent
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
