import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Omacam

ApplicationWindow {
    id: win
    width: 432
    height: 768
    minimumWidth: 320
    minimumHeight: 480
    visible: true
    title: "Omacam"
    color: "black"

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // The preview is always dark, whatever the theme, so what lies on it is
    // drawn in white.
    readonly property color onPreview: "white"

    // The driver names its cameras in English; the window gives the rear
    // ones their zoom and words the front one.
    function lensLabel(name) {
        if (name.indexOf("Tele") === 0)
            return "2×"
        if (name.indexOf("Front") === 0)
            return qsTr("Front")
        if (name.indexOf("Rear") === 0)
            return "1×"
        return name
    }

    function clock(seconds) {
        const minutes = Math.floor(seconds / 60)
        const rest = seconds % 60
        return minutes.toLocaleString(Qt.locale(), 'f', 0).padStart(2, (0).toLocaleString(Qt.locale(), 'f', 0))
            + ":" + rest.toLocaleString(Qt.locale(), 'f', 0).padStart(2, (0).toLocaleString(Qt.locale(), 'f', 0))
    }

    function biasText(step) {
        const stops = (step - 6) / 3
        return (stops > 0 ? "+" : "") + stops.toLocaleString(Qt.locale(), 'f', 1)
    }

    Shortcut { sequence: "?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "Space"; onActivated: backend.primaryAction() }
    Shortcut { sequence: "V"; onActivated: backend.setVideoMode(!backend.videoMode) }
    Shortcut { sequence: "C"; onActivated: backend.nextCamera() }
    Shortcut { sequence: "F"; onActivated: backend.refocus() }
    Shortcut { sequence: "L"; onActivated: backend.setLocked(!backend.locked) }
    Shortcut { sequence: "Up"; onActivated: backend.setExposureBias(backend.exposureBias + 1) }
    Shortcut { sequence: "Down"; onActivated: backend.setExposureBias(backend.exposureBias - 1) }
    Shortcut { sequence: "O"; onActivated: backend.openLast() }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        Preview {
            id: preview
            objectName: "preview"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: controls.top
            source: backend
            Component.onCompleted: backend.start()

            // A tap focuses there and then; holding locks focus and exposure.
            MouseArea {
                anchors.fill: parent
                onClicked: (mouse) => {
                    focusRing.x = mouse.x - focusRing.width / 2
                    focusRing.y = mouse.y - focusRing.height / 2
                    focusFade.restart()
                    backend.refocus()
                }
                onPressAndHold: backend.setLocked(!backend.locked)
            }

            Rectangle {
                id: focusRing
                width: 72
                height: 72
                color: "transparent"
                border.color: theme.accent
                border.width: 2
                radius: Math.min(4, theme.radius)
                opacity: 0
                SequentialAnimation {
                    id: focusFade
                    NumberAnimation { target: focusRing; property: "opacity"; to: 1; duration: 80 }
                    PauseAnimation { duration: 700 }
                    NumberAnimation { target: focusRing; property: "opacity"; to: 0; duration: 300 }
                }
            }

            // What is wrong, said in the window rather than worked around.
            Label {
                objectName: "problem"
                anchors.centerIn: parent
                width: parent.width - 48
                visible: backend.problem !== ""
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: win.onPreview
                font.pixelSize: 18
                text: backend.problem === "nocamera" ? qsTr("No camera found")
                    : backend.problem === "camera" ? qsTr("The camera stopped: %1").arg(backend.problemDetail)
                    : backend.problem === "recorder" ? qsTr("Could not save to %1").arg(backend.problemDetail)
                    : ""
            }

            RowLayout {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 12
                spacing: 12

                Label {
                    objectName: "recordingClock"
                    visible: backend.recording
                    text: "● " + win.clock(backend.recordedSeconds) + (translator.language ? "" : "")
                    color: theme.colors.red
                    font.pixelSize: 18
                    font.bold: true
                }
                // The video's size and rate; a tap takes the next.
                Chip {
                    objectName: "videoQuality"
                    visible: backend.videoMode && !backend.recording && backend.videoQualities.length > 1
                    text: backend.videoQualities[backend.videoQuality] || ""
                    on: true
                    onTapped: backend.nextVideoQuality()
                }
                Item { Layout.fillWidth: true }
                Label {
                    objectName: "lockLabel"
                    visible: backend.locked
                    text: qsTr("Locked")
                    color: theme.accent
                    font.pixelSize: 14
                    font.bold: true
                }
                Label {
                    objectName: "biasLabel"
                    visible: backend.exposureBias !== 6
                    text: win.biasText(backend.exposureBias) + (translator.language ? "" : "")
                    color: win.onPreview
                    font.pixelSize: 14
                    font.bold: true
                }
            }

            // Exposure, brighter upwards, along the trailing edge.
            Slider {
                id: bias
                objectName: "bias"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.rightMargin: 4
                height: Math.min(260, parent.height * 0.5)
                orientation: Qt.Vertical
                from: 0
                to: 12
                stepSize: 1
                snapMode: Slider.SnapAlways
                value: backend.exposureBias
                focusPolicy: Qt.NoFocus
                onMoved: backend.setExposureBias(Math.round(value))
            }
        }

        Rectangle {
            id: controls
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: column.implicitHeight + 24
            color: theme.background

            ColumnLayout {
                id: column
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: 12
                spacing: 8

                // Focus: automatic, or by hand along the slider.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Chip {
                        objectName: "autoFocus"
                        text: qsTr("Auto focus")
                        on: backend.autoFocus
                        onTapped: backend.setAutoFocus(!backend.autoFocus)
                    }
                    Slider {
                        objectName: "focus"
                        Layout.fillWidth: true
                        from: 0
                        to: 255
                        value: backend.focusPosition
                        opacity: backend.autoFocus ? 0.4 : 1
                        focusPolicy: Qt.NoFocus
                        onMoved: backend.setFocusPosition(Math.round(value))
                    }
                }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 4

                    Repeater {
                        model: backend.cameras
                        delegate: Chip {
                            required property string modelData
                            required property int index
                            objectName: "lens" + index
                            text: win.lensLabel(modelData)
                            on: backend.camera === index
                            onTapped: backend.selectCamera(index)
                        }
                    }
                }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 24

                    Label {
                        objectName: "photoMode"
                        text: qsTr("Photo")
                        font.bold: !backend.videoMode
                        color: backend.videoMode ? theme.foreground : theme.accent
                        TapHandler { onTapped: backend.setVideoMode(false) }
                    }
                    Label {
                        objectName: "videoMode"
                        // Videos need the hardware encoder.
                        visible: backend.canRecord
                        text: qsTr("Video")
                        font.bold: backend.videoMode
                        color: backend.videoMode ? theme.accent : theme.foreground
                        TapHandler { onTapped: backend.setVideoMode(true) }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true

                    // The last photo or video, opened by a tap.
                    Rectangle {
                        objectName: "last"
                        Layout.preferredWidth: 56
                        Layout.preferredHeight: 56
                        radius: Math.min(4, theme.radius)
                        color: "transparent"
                        border.color: theme.colors.selection
                        border.width: 1
                        clip: true

                        Image {
                            anchors.fill: parent
                            anchors.margins: 1
                            visible: backend.lastFile.endsWith(".jpg")
                            source: visible ? "file://" + backend.lastFile : ""
                            sourceSize.width: 112
                            sourceSize.height: 112
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            cache: false
                        }
                        Label {
                            anchors.centerIn: parent
                            visible: backend.lastFile.endsWith(".mp4")
                            text: "▶"
                            font.pixelSize: 22
                        }
                        TapHandler { onTapped: backend.openLast() }
                    }

                    Item { Layout.fillWidth: true }

                    // The shutter: a ring with a disc, red and square while
                    // a video records.
                    Rectangle {
                        id: shutter
                        objectName: "shutter"
                        Layout.preferredWidth: 76
                        Layout.preferredHeight: 76
                        radius: 38
                        color: "transparent"
                        border.color: theme.foreground
                        border.width: 3
                        opacity: backend.busy || backend.problem !== "" ? 0.4 : 1

                        Rectangle {
                            anchors.centerIn: parent
                            width: backend.recording ? 30 : shutterTap.pressed ? 56 : 62
                            height: width
                            radius: backend.recording ? Math.min(4, theme.radius) : width / 2
                            color: backend.videoMode ? theme.colors.red : theme.foreground
                            Behavior on width { NumberAnimation { duration: 90 } }
                        }
                        TapHandler {
                            id: shutterTap
                            onTapped: backend.primaryAction()
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Chip {
                        objectName: "flip"
                        Layout.preferredWidth: 56
                        Layout.preferredHeight: 56
                        text: "⟲"
                        fontSize: 24
                        Accessible.name: qsTr("Switch between front and rear")
                        onTapped: backend.flip()
                    }
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "Space", action: qsTr("Take a photo, or start and stop a video") },
                    { keys: "V", action: qsTr("Switch between photo and video") },
                    { keys: "C", action: qsTr("Next camera") },
                    { keys: "F", action: qsTr("Focus again") },
                    { keys: "L", action: qsTr("Lock focus and exposure") },
                    { keys: "↑ ↓", action: qsTr("Brighter or darker") },
                    { keys: "O", action: qsTr("Open the last photo or video") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 64
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
