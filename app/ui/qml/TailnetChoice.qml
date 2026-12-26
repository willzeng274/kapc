import QtQuick
import kapc.view

// One of the computers that Tailscale knows.
Choice {
    id: choice

    required property Program program
    // Of the one that is chosen now.
    required property var addresses

    signal picked(string address)

    name: qsTr("Tailscale device")
    model: program.tailnet.map(computer =>
        computer.online ? computer.name : qsTr("%1 (offline)").arg(computer.name))
    chosen: program.tailnet.findIndex(computer =>
        computer.addresses.some(address => addresses.includes(address)))
    displayText: currentIndex < 0 ? qsTr("Choose a Tailscale device") : currentText
    onAsked: index => picked(program.tailnet[index].addresses[0])
}
