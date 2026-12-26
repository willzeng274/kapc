import QtQuick
import QtQuick.Layouts

// How to show a screen, for all devices or for one.
ColumnLayout {
    id: rows

    // With a quality, perSecond and leastPerSecond, as Preferences and Device have them.
    required property var source
    // For one device each can also be 0, which is what is set for all.
    property bool canInherit: false

    readonly property var qualities: [qsTr("Data saver"), qsTr("Balanced"), qsTr("High"), qsTr("Maximum")]
    readonly property var rates: [30, 60, 120]
    readonly property int first: canInherit ? 0 : 1
    readonly property var inherited: canInherit ? [qsTr("Use global")] : []

    spacing: Theme.radius.medium

    FormRow {
        text: qsTr("Video quality")
        Choice {
            name: qsTr("Video quality")
            model: rows.inherited.concat(rows.qualities)
            chosen: rows.source.quality - rows.first
            onAsked: index => rows.source.quality = index + rows.first
        }
    }
    FormRow {
        text: qsTr("Frame rate")
        Segments {
            visible: !rows.canInherit
            name: qsTr("Frame rate")
            choices: rows.rates.map(rate => ({ text: qsTr("%1 fps").arg(rate), value: rate }))
            chosen: rows.source.perSecond
            onAsked: rate => rows.source.perSecond = rate
        }
        Choice {
            visible: rows.canInherit
            name: qsTr("Frame rate")
            model: rows.inherited.concat(rows.rates.map(rate => qsTr("%1 fps").arg(rate)))
            chosen: rows.rates.indexOf(rows.source.perSecond) + 1
            onAsked: index => rows.source.perSecond = index === 0 ? 0 : rows.rates[index - 1]
        }
    }
    FormRow {
        text: qsTr("Minimum frame rate")
        Stepper {
            readonly property int fewest: 5

            name: qsTr("Minimum frame rate")
            // One below the fewest stands for what is set for all.
            from: rows.canInherit ? fewest - 1 : fewest
            to: 60
            chosen: rows.source.leastPerSecond || from
            textFromValue: value => value < fewest ? qsTr("Use global") : String(value)
            valueFromText: text => parseInt(text) || from
            onAsked: value => rows.source.leastPerSecond = value < fewest ? 0 : value
        }
    }
}
