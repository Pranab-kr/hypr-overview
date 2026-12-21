import QtQuick
import QtQuick.Layouts
import Quickshell
import qs.Commons
import qs.Widgets

Item {
    id: root
    property var pluginApi: null
    property ShellScreen screen
    property string widgetId: ""
    property string section: ""
    property int sectionWidgetIndex: -1
    property int sectionWidgetsCount: 0

    readonly property string binaryPath: pluginApi?.pluginSettings?.binaryPath || "hypr-overview"

    implicitWidth: Math.round(Style.capsuleHeight)
    implicitHeight: Math.round(Style.capsuleHeight)

    Rectangle {
        anchors.fill: parent
        radius: Style.radiusM
        color: mouseArea.containsMouse ? Color.mHover : Color.mSurfaceVariant

        NIcon {
            anchors.centerIn: parent
            icon: "layout-grid"
            color: mouseArea.containsMouse ? Color.mOnHover : Color.mOnSurface
        }

        MouseArea {
            id: mouseArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: Quickshell.execDetached([root.binaryPath, "toggle"])
        }
    }
}
