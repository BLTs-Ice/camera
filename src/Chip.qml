import QtQuick
import QtQuick.Controls

// A flat, tappable label that fills with the accent when it is on. Drawn
// from a plain rectangle, so it looks the same when the window is rendered
// in software, where Material's own button backgrounds don't appear.
Rectangle {
    id: chip

    property string text
    property bool on: false
    property int fontSize: 14
    signal tapped()

    implicitWidth: Math.max(48, label.implicitWidth + 28)
    implicitHeight: 40
    radius: theme.radius
    color: on ? theme.accent : "transparent"
    opacity: tap.pressed ? 0.7 : 1
    Accessible.role: Accessible.Button
    Accessible.name: text

    Label {
        id: label
        anchors.centerIn: parent
        text: chip.text
        font.pixelSize: chip.fontSize
        color: chip.on ? theme.accentForeground : theme.foreground
    }
    TapHandler {
        id: tap
        onTapped: chip.tapped()
    }
}
