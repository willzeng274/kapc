import QtQuick
import QtQuick.Controls.Basic

// One of many, by its place in the list.
ComboBox {
    id: choice

    required property string name
    required property int chosen

    signal asked(int index)

    implicitWidth: Theme.size.column
    implicitHeight: Theme.size.control
    leftPadding: 10
    rightPadding: 26
    font.pixelSize: Theme.font.small
    hoverEnabled: true
    Accessible.name: name

    // Choosing one replaces what currentIndex was bound to, so follow by hand.
    Component.onCompleted: currentIndex = chosen
    onChosenChanged: currentIndex = chosen
    onModelChanged: currentIndex = chosen
    onActivated: index => {
        asked(index);
        currentIndex = chosen;
    }

    contentItem: Words {
        Accessible.ignored: true // It is the name of all of it.
        text: choice.displayText
        font: choice.font
        verticalAlignment: Text.AlignVCenter
    }
    indicator: Icon {
        x: choice.width - width - 9
        anchors.verticalCenter: parent.verticalCenter
        width: 10
        height: 10
        name: "down"
        color: Theme.color.secondary
    }
    background: InputFrame {
        focused: choice.visualFocus || choice.popup.visible
        hovered: choice.hovered
    }
    delegate: ItemDelegate {
        id: option

        required property var modelData
        required property int index

        width: ListView.view.width
        implicitHeight: Theme.size.control
        highlighted: choice.highlightedIndex === index
        Accessible.role: Accessible.MenuItem
        Accessible.name: modelData

        contentItem: Words {
            Accessible.ignored: true // It is the name of all of it.
            text: option.modelData
            font: choice.font
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: Theme.radius.small
            color: option.highlighted ? Theme.color.hover : "transparent"
        }
    }
    popup: Popup {
        y: choice.height + 4
        width: choice.width
        padding: 4
        // The list is still empty when this is asked for the first time.
        implicitHeight: Math.min(choice.count * Theme.size.control, 9 * Theme.size.control) + 2 * padding

        contentItem: ListView {
            clip: true
            model: choice.popup.visible ? choice.delegateModel : null
            currentIndex: choice.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: Scroller {}
        }
        background: Rectangle {
            radius: Theme.radius.medium
            color: Theme.color.elevated
            border.color: Theme.color.border
        }
    }
}
