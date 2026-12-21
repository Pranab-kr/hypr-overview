import QtQuick
import QtQuick.Layouts
import qs.Commons
import qs.Widgets

ColumnLayout {
    id: root
    property var pluginApi: null
    spacing: Style.marginM

    function saveSettings() {
        if (!pluginApi) return;
        pluginApi.saveSettings();
    }

    NToggle {
        Layout.fillWidth: true
        label: pluginApi?.tr("settings.sync-theme") || "Sync Noctalia Theme"
        checked: pluginApi?.pluginSettings?.syncNoctaliaTheme ?? true
        onToggled: checked => {
            if (!pluginApi) return;
            pluginApi.pluginSettings.syncNoctaliaTheme = checked;
            saveSettings();
        }
    }

    NToggle {
        Layout.fillWidth: true
        label: pluginApi?.tr("settings.glass-mode") || "Glassmorphism Mode"
        checked: pluginApi?.pluginSettings?.glassMode ?? false
        onToggled: checked => {
            if (!pluginApi) return;
            pluginApi.pluginSettings.glassMode = checked;
            saveSettings();
        }
    }

    NToggle {
        Layout.fillWidth: true
        label: pluginApi?.tr("settings.hide-empty-rows") || "Hide Empty Rows"
        checked: pluginApi?.pluginSettings?.hideEmptyRows ?? true
        onToggled: checked => {
            if (!pluginApi) return;
            pluginApi.pluginSettings.hideEmptyRows = checked;
            saveSettings();
        }
    }

    NToggle {
        Layout.fillWidth: true
        label: pluginApi?.tr("settings.scrolling-mode") || "Vertical Scrolling Strip Mode"
        checked: pluginApi?.pluginSettings?.scrollingMode ?? false
        onToggled: checked => {
            if (!pluginApi) return;
            pluginApi.pluginSettings.scrollingMode = checked;
            saveSettings();
        }
    }
}
