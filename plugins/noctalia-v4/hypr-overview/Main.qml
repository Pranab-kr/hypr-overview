import QtQuick
import Quickshell
import Quickshell.Io
import qs.Commons

Item {
    id: root
    property var pluginApi: null

    readonly property string binaryPath: pluginApi?.pluginSettings?.binaryPath || "hypr-overview"
    readonly property bool syncTheme: pluginApi?.pluginSettings?.syncNoctaliaTheme ?? true

    function runCmd(args) {
        Quickshell.execDetached([root.binaryPath].concat(args));
    }

    function pushConfig() {
        const s = pluginApi?.pluginSettings;
        if (!s) return;
        const payload = JSON.stringify({
            appearance: { colorSource: root.syncTheme ? "noctalia" : "default" },
            overview: {
                rows: s.rows ?? 2,
                columns: s.columns ?? 5,
                scale: s.scale ?? 0.16,
                hideEmptyRows: s.hideEmptyRows ?? true,
                closeOnFocusLoss: s.closeOnFocusLoss ?? true,
                previewsEnabled: s.previewsEnabled ?? true,
                previewMode: s.previewMode ?? "live",
                showSpecialWorkspaces: s.showSpecialWorkspaces ?? true,
                showNamedWorkspaces: s.showNamedWorkspaces ?? true,
                scrolling: { enable: s.scrollingMode ?? false },
                effects: {
                    glassMode: s.glassMode ?? false,
                    enableBlur: s.enableBlur ?? false,
                    enableBackdrop: s.enableBackdrop ?? false
                }
            },
            position: { topMargin: s.topMargin ?? 100 },
            windowPreview: {
                showIcons: s.showIcons ?? true,
                cropToFill: s.cropToFill ?? false
            }
        });
        runCmd(["set-config", payload]);
    }

    function pushTheme() {
        if (!root.syncTheme || typeof Color === "undefined") return;
        const payload = JSON.stringify({
            darkmode: true,
            primary: String(Color.mPrimary ?? "#E5B6F2"),
            on_primary: String(Color.mOnPrimary ?? "#452152"),
            secondary: String(Color.mSecondary ?? "#D5C0D7"),
            on_secondary: String(Color.mOnSecondary ?? "#392C3D"),
            surface: String(Color.mSurface ?? "#161217"),
            on_surface: String(Color.mOnSurface ?? "#EAE0E7"),
            surface_variant: String(Color.mSurfaceVariant ?? "#231E23"),
            on_surface_variant: String(Color.mOnSurfaceVariant ?? "#CFC3CD"),
            outline: String(Color.mOutline ?? "#988E97"),
            shadow: String(Color.mShadow ?? "#000000")
        });
        runCmd(["set-theme", payload]);
    }

    Process {
        id: daemonProc
        command: [root.binaryPath, "daemon"]
        running: true
        onRunningChanged: {
            if (running) {
                syncDelayTimer.restart();
            }
        }
    }

    Timer {
        id: syncDelayTimer
        interval: 400
        repeat: false
        onTriggered: {
            root.pushConfig();
            root.pushTheme();
        }
    }

    Connections {
        target: typeof Color !== "undefined" ? Color : null
        ignoreUnknownSignals: true
        function onMPrimaryChanged() { root.pushTheme(); }
        function onMSurfaceChanged() { root.pushTheme(); }
    }

    IpcHandler {
        target: "plugin:hypr-overview"

        function toggle() { root.runCmd(["toggle"]); }
        function open() { root.runCmd(["open"]); }
        function close() { root.runCmd(["close"]); }
        function cycle() { root.runCmd(["cycle"]); }
        function cycleBack() { root.runCmd(["cycleBack"]); }
        function reload() {
            root.runCmd(["reload"]);
            root.pushConfig();
            root.pushTheme();
        }
    }

    Component.onCompleted: syncDelayTimer.start()
    Component.onDestruction: runCmd(["quit"])
}
