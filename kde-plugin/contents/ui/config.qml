import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kquickcontrols as KQuickControls
import org.kde.plasma.plasma5support as Plasma5Support

ColumnLayout {
    id: root
    spacing: Kirigami.Units.largeSpacing

    property string cfg_WorkshopDir
    property string cfg_WallpaperPath
    property int cfg_Fps
    property bool cfg_EnableAudio
    property string cfg_PropsJson

    property var wallpaperList: []
    property var propDefs: []
    property var propValues: ({})
    property string currentPreview: ""
    property bool syncingJson: false

    readonly property string helperScript: {
        var u = Qt.resolvedUrl("../scripts/we-scene-helper.py").toString();
        return u.startsWith("file://") ? decodeURIComponent(u.slice(7)) : u;
    }

    function shellQuote(s) {
        return "'" + String(s).replace(/'/g, "'\\''") + "'";
    }

    function parsePropsJson() {
        try {
            var obj = JSON.parse(cfg_PropsJson || "{}");
            if (obj && typeof obj === "object") return obj;
        } catch (e) {}
        return {};
    }

    function setPropValue(key, val) {
        var cur = parsePropsJson();
        cur[key] = val;
        propValues = cur;
        syncingJson = true;
        cfg_PropsJson = JSON.stringify(cur, null, 2);
        rawJsonEdit.text = cfg_PropsJson;
        syncingJson = false;
    }

    function getPropValue(key, defaultVal) {
        if (propValues && propValues.hasOwnProperty(key)) {
            return propValues[key];
        }
        return defaultVal;
    }

    function weColorToQColor(str) {
        if (!str || typeof str !== "string") return Qt.rgba(1, 1, 1, 1);
        var parts = str.trim().split(/\s+/);
        if (parts.length >= 3) {
            var r = parseFloat(parts[0]);
            var g = parseFloat(parts[1]);
            var b = parseFloat(parts[2]);
            if (r > 1 || g > 1 || b > 1) { r /= 255; g /= 255; b /= 255; }
            return Qt.rgba(Math.max(0, Math.min(1, r)), Math.max(0, Math.min(1, g)), Math.max(0, Math.min(1, b)), 1.0);
        }
        return Qt.rgba(1, 1, 1, 1);
    }

    function qColorToWeString(c) {
        return c.r.toFixed(5) + " " + c.g.toFixed(5) + " " + c.b.toFixed(5);
    }

    Plasma5Support.DataSource {
        id: listExec
        engine: "executable"
        connectedSources: []
        onNewData: function(sourceName, data) {
            var out = (data["stdout"] || "").trim();
            disconnectSource(sourceName);
            try {
                var arr = JSON.parse(out);
                if (Array.isArray(arr)) {
                    wallpaperList = arr;
                    // Sync combo selection with cfg_WallpaperPath
                    for (var i = 0; i < arr.length; ++i) {
                        if (arr[i].path === cfg_WallpaperPath) {
                            wallpaperCombo.currentIndex = i;
                            break;
                        }
                    }
                }
            } catch (e) {}
        }
    }

    Plasma5Support.DataSource {
        id: propsExec
        engine: "executable"
        connectedSources: []
        onNewData: function(sourceName, data) {
            var out = (data["stdout"] || "").trim();
            disconnectSource(sourceName);
            if (sourceName.indexOf("--save-props") >= 0 || sourceName.indexOf("--reset-props") >= 0) {
                return;
            }
            try {
                var res = JSON.parse(out);
                currentPreview = res.preview ? ("file://" + res.preview) : "";
                // Auto-restore saved overrides for this wallpaper when switching
                if (res.savedOverrides && typeof res.savedOverrides === "object") {
                    var savedKeys = Object.keys(res.savedOverrides);
                    if (savedKeys.length > 0 && (cfg_PropsJson === "{}" || cfg_PropsJson === "")) {
                        propValues = res.savedOverrides;
                        syncingJson = true;
                        cfg_PropsJson = JSON.stringify(res.savedOverrides, null, 2);
                        rawJsonEdit.text = cfg_PropsJson;
                        syncingJson = false;
                    }
                }
                propDefs = res.properties || [];
            } catch (e) {
                propDefs = [];
            }
        }
    }

    function saveCurrentProps() {
        var wp = cfg_WallpaperPath || "";
        if (!wp) return;
        var props = cfg_PropsJson || "{}";
        var b64 = Qt.btoa(unescape(encodeURIComponent(props)));
        propsExec.connectSource("python3 " + shellQuote(helperScript) + " --save-props " + shellQuote(wp) + " " + shellQuote(b64));
    }

    function resetCurrentProps() {
        var wp = cfg_WallpaperPath || "";
        syncingJson = true;
        cfg_PropsJson = "{}";
        propValues = {};
        rawJsonEdit.text = "{}";
        syncingJson = false;
        if (wp) {
            propsExec.connectSource("python3 " + shellQuote(helperScript) + " --reset-props " + shellQuote(wp));
            loadWallpaperProps();
        }
    }

    function refreshList() {
        var dir = cfg_WorkshopDir || "";
        if (!dir) return;
        listExec.connectSource("python3 " + shellQuote(helperScript) + " --list " + shellQuote(dir));
    }

    function loadWallpaperProps() {
        var wp = cfg_WallpaperPath || "";
        if (!wp) return;
        propsExec.connectSource("python3 " + shellQuote(helperScript) + " --read-props " + shellQuote(wp));
    }

    Component.onCompleted: {
        propValues = parsePropsJson();
        rawJsonEdit.text = cfg_PropsJson || "{}";
        refreshList();
        loadWallpaperProps();
    }

    Kirigami.FormLayout {
        Layout.fillWidth: true

        RowLayout {
            Kirigami.FormData.label: "创意工坊目录："
            Layout.fillWidth: true
            QQC2.TextField {
                Layout.fillWidth: true
                text: cfg_WorkshopDir
                onTextEdited: cfg_WorkshopDir = text
            }
            QQC2.Button {
                text: "扫描"
                icon.name: "view-refresh"
                onClicked: refreshList()
            }
        }

        QQC2.ComboBox {
            id: wallpaperCombo
            Kirigami.FormData.label: "选择 Scene 壁纸："
            Layout.fillWidth: true
            model: wallpaperList
            textRole: "title"
            onActivated: function(index) {
                if (index >= 0 && index < wallpaperList.length) {
                    cfg_WallpaperPath = wallpaperList[index].path;
                    cfg_PropsJson = "{}";
                    propValues = {};
                    rawJsonEdit.text = "{}";
                    loadWallpaperProps();
                }
            }
        }

        RowLayout {
            Kirigami.FormData.label: "壁纸路径 / .pkg："
            Layout.fillWidth: true
            QQC2.TextField {
                Layout.fillWidth: true
                text: cfg_WallpaperPath
                onEditingFinished: {
                    cfg_WallpaperPath = text;
                    loadWallpaperProps();
                }
            }
            QQC2.Button {
                text: "读取配置"
                onClicked: loadWallpaperProps()
            }
        }

        Image {
            Kirigami.FormData.label: "预览："
            visible: currentPreview !== ""
            source: currentPreview
            Layout.preferredWidth: 280
            Layout.preferredHeight: 158
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
        }

        QQC2.SpinBox {
            Kirigami.FormData.label: "目标帧率 (FPS)："
            from: 15
            to: 144
            value: cfg_Fps
            onValueModified: cfg_Fps = value
        }

        QQC2.CheckBox {
            Kirigami.FormData.label: "音频频谱响应："
            text: "捕获系统音频 (@DEFAULT_MONITOR@)"
            checked: cfg_EnableAudio
            onToggled: cfg_EnableAudio = checked
        }
    }

    Kirigami.Separator {
        Layout.fillWidth: true
    }

    RowLayout {
        Layout.fillWidth: true
        Kirigami.Heading {
            level: 3
            text: "壁纸属性配置（来自 project.json）"
            Layout.fillWidth: true
        }
        QQC2.Button {
            text: "保存配置"
            icon.name: "document-save"
            onClicked: root.saveCurrentProps()
        }
        QQC2.Button {
            text: "恢复默认"
            icon.name: "edit-undo"
            onClicked: root.resetCurrentProps()
        }
    }

    QQC2.Label {
        visible: propDefs.length === 0
        text: "当前壁纸未在 project.json 中声明可配置属性。"
        opacity: 0.7
    }

    Kirigami.FormLayout {
        Layout.fillWidth: true
        visible: propDefs.length > 0

        Repeater {
            model: propDefs

            delegate: Item {
                id: propRow
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: rowLoader.implicitHeight
                Kirigami.FormData.label: (modelData.type === "group" || modelData.type === "text") ? "" : (modelData.label + "：")
                Kirigami.FormData.isSection: (modelData.type === "group" || modelData.type === "text")

                Loader {
                    id: rowLoader
                    anchors.left: parent.left
                    anchors.right: parent.right
                    sourceComponent: {
                        switch (propRow.modelData.type) {
                        case "bool": return boolComp;
                        case "slider": return sliderComp;
                        case "combo": return comboComp;
                        case "color": return colorComp;
                        case "textinput": return textInputComp;
                        default: return headingComp;
                        }
                    }
                    property var prop: propRow.modelData
                }
            }
        }
    }

    Component {
        id: headingComp
        Kirigami.Heading {
            level: 4
            text: prop.label
            wrapMode: Text.WordWrap
        }
    }

    Component {
        id: boolComp
        QQC2.CheckBox {
            checked: Boolean(root.getPropValue(prop.key, prop.value))
            onToggled: root.setPropValue(prop.key, checked)
        }
    }

    Component {
        id: sliderComp
        RowLayout {
            spacing: Kirigami.Units.smallSpacing
            QQC2.Slider {
                id: sld
                Layout.fillWidth: true
                from: prop.min !== undefined ? prop.min : 0
                to: prop.max !== undefined ? prop.max : 1
                stepSize: prop.step !== undefined ? prop.step : 0.01
                value: Number(root.getPropValue(prop.key, prop.value))
                onMoved: root.setPropValue(prop.key, Number(value.toFixed(4)))
            }
            QQC2.Label {
                text: sld.value.toFixed(2)
                Layout.minimumWidth: 48
            }
        }
    }

    Component {
        id: comboComp
        QQC2.ComboBox {
            model: prop.options || []
            textRole: "label"
            Component.onCompleted: {
                var cur = String(root.getPropValue(prop.key, prop.value));
                var opts = prop.options || [];
                for (var i = 0; i < opts.length; ++i) {
                    if (String(opts[i].value) === cur) {
                        currentIndex = i;
                        break;
                    }
                }
            }
            onActivated: function(idx) {
                var opts = prop.options || [];
                if (idx >= 0 && idx < opts.length) {
                    root.setPropValue(prop.key, opts[idx].value);
                }
            }
        }
    }

    Component {
        id: colorComp
        KQuickControls.ColorButton {
            color: root.weColorToQColor(String(root.getPropValue(prop.key, prop.value)))
            dialogTitle: prop.label
            onAccepted: root.setPropValue(prop.key, root.qColorToWeString(color))
        }
    }

    Component {
        id: textInputComp
        QQC2.TextField {
            text: String(root.getPropValue(prop.key, prop.value || ""))
            onEditingFinished: root.setPropValue(prop.key, text)
        }
    }

    Kirigami.Separator {
        Layout.fillWidth: true
    }

    QQC2.CheckBox {
        id: showRawCheck
        text: "显示 / 手动编辑配置 JSON"
        checked: false
    }

    QQC2.ScrollView {
        visible: showRawCheck.checked
        Layout.fillWidth: true
        Layout.preferredHeight: 160
        QQC2.TextArea {
            id: rawJsonEdit
            font.family: "monospace"
            wrapMode: TextEdit.Wrap
            onTextChanged: {
                if (!root.syncingJson) {
                    try {
                        var parsed = JSON.parse(text);
                        if (parsed && typeof parsed === "object") {
                            root.propValues = parsed;
                            root.cfg_PropsJson = text;
                        }
                    } catch (e) {}
                }
            }
        }
    }
}
