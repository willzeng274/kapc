import QtQuick
import kapc.view

// Everyone in the call, above all other windows.
SessionBar {
    id: bar

    required property Program program
    readonly property Call call: program.call
    readonly property bool isCalling: call.calling.length > 0

    signal addAsked

    place: FloatingWindow.Bottom
    floating: call.isIn || isCalling
    dotColor: isCalling ? Theme.color.busy : Theme.color.online
    dotName: isCalling ? qsTr("Calling") : qsTr("In a call")
    text: isCalling ? qsTr("Calling %1…").arg(call.calling.join(", ")) : qsTr("Call")

    BarDivider {
        visible: bar.call.isIn
    }
    PersonButton {
        visible: bar.call.isIn
        text: qsTr("You")
        muted: bar.call.muted
        speaks: bar.call.speaks
        hint: bar.call.muted ? qsTr("Turn your microphone on") : qsTr("Mute yourself")
        onTriggered: bar.call.muted = !bar.call.muted
    }
    Repeater {
        model: bar.call.others
        PersonButton {
            required property int index
            required property string name

            text: name
            hint: qsTr("Mute %1 for everyone").arg(name)
            whyNot: muted ? qsTr("Only %1 can turn that microphone on").arg(name) : ""
            onTriggered: bar.call.muteOther(index)
        }
    }
    BarDivider {}
    IconButton {
        visible: bar.call.isIn
        showsHint: false
        iconName: "plus"
        hint: qsTr("Call someone else too")
        onTriggered: bar.addAsked()
    }
    ActionButton {
        small: true
        showsHint: false
        kind: ActionButton.Danger
        text: bar.call.isIn ? qsTr("Leave") : qsTr("Cancel")
        hint: bar.call.isIn ? qsTr("Leave the call. The others stay in it") : qsTr("Stop calling")
        onTriggered: bar.call.leave()
    }
}
