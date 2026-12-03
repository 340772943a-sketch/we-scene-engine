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

    readonly property bool isZh: Qt.locale().name.toLowerCase().indexOf("zh") === 0
    function tr(zh, en) { return isZh ? zh : en; }

    property bool engineInstalled: true
    property string enginePath: ""
    property bool installingEngine: false
    property string engineError: ""
    property bool installJustSucceeded: false

    readonly property string helperScript: {
        var u = Qt.resolvedUrl("../scripts/we-scene-helper.py").toString();
        return u.startsWith("file://") ? decodeURIComponent(u.slice(7)) : u;
    }

    function shellQuote(s) {
        return "'" + String(s).replace(/'/g, "'\\''") + "'";
    }

    function toAsciiJsonB64(str) {
        var ascii = String(str || "{}").replace(/[^\x00-\x7F]/g, function(ch) {
            return "\\u" + ("0000" + ch.charCodeAt(0).toString(16)).slice(-4);
        });
        return Qt.btoa(ascii);
    }

    function isCorruptedMojibake(val) {
        return typeof val === "string" && (val.indexOf("\u00c3\u0083\u00c2") >= 0 || val.indexOf("\u00c3\u0082\u00c2") >= 0);
    }

    function parsePropsJson() {
        try {
            var obj = JSON.parse(cfg_PropsJson || "{}");
            if (obj && typeof obj === "object") {
                var changed = false;
                for (var k in obj) {
                    if (Object.prototype.hasOwnProperty.call(obj, k) && isCorruptedMojibake(obj[k])) {
                        delete obj[k];
                        changed = true;
                    }
                }
                if (changed) {
                    syncingJson = true;
                    cfg_PropsJson = JSON.stringify(obj, null, 2);
                    rawJsonEdit.text = cfg_PropsJson;
                    syncingJson = false;
                }
                return obj;
            }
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

    Plasma5Support.DataSource {
        id: engineExec
        engine: "executable"
        connectedSources: []
        onNewData: function(sourceName, data) {
            var out = (data["stdout"] || "").trim();
            var errOut = (data["stderr"] || "").trim();
            disconnectSource(sourceName);
            if (sourceName.indexOf("--check-engine") >= 0) {
                try {
                    var info = JSON.parse(out);
                    engineInstalled = Boolean(info.installed);
                    enginePath = info.path || "";
                } catch (e) {
                    engineInstalled = false;
                }
            } else if (sourceName.indexOf("--install-engine") >= 0) {
                installingEngine = false;
                try {
                    var res = JSON.parse(out);
                    engineInstalled = Boolean(res.ok);
                    enginePath = res.path || "";
                    installJustSucceeded = Boolean(res.ok);
                    engineError = res.error || "";
                } catch (e) {
                    engineInstalled = false;
                    installJustSucceeded = false;
                    engineError = errOut || String(e);
                }
            }
        }
    }

    function checkEngine() {
        engineExec.connectSource("python3 " + shellQuote(helperScript) + " --check-engine");
    }

    function installEngine() {
        if (installingEngine) return;
        installingEngine = true;
        engineError = "";
        installJustSucceeded = false;
        engineExec.connectSource("python3 " + shellQuote(helperScript) + " --install-engine");
    }

    function saveCurrentProps() {
        var wp = cfg_WallpaperPath || "";
        if (!wp) return;
        var props = cfg_PropsJson || "{}";
        var b64 = toAsciiJsonB64(props);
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
        checkEngine();
        refreshList();
        loadWallpaperProps();
    }

    Kirigami.InlineMessage {
        Layout.fillWidth: true
        visible: !root.engineInstalled || root.installingEngine || root.installJustSucceeded || root.engineError !== ""
        type: root.engineError !== "" ? Kirigami.MessageType.Error : (root.installJustSucceeded ? Kirigami.MessageType.Positive : Kirigami.MessageType.Warning)
        text: {
            if (root.installingEngine) {
                return root.tr(
                    "正在自动下载并部署免依赖渲染核心（约 74 MB），请稍候…",
                    "Downloading and extracting portable renderer core (~74 MB), please wait…"
                );
            }
            if (root.engineError !== "") {
                return root.tr("渲染核心下载失败：", "Failed to download renderer core: ") + root.engineError;
            }
            if (root.installJustSucceeded) {
                return root.tr(
                    "渲染核心安装完成，现可直接选择壁纸并点击应用！",
                    "Renderer core installed! Select a wallpaper and click Apply."
                );
            }
            return root.tr(
                "未检测到渲染核心。点击右侧按钮即可一键自动安装（或直接选壁纸点应用时后台自动下载），无需手动打开 GitHub。",
                "Renderer core not found. Click Download Core for one-click setup (or just Apply a wallpaper to auto-download in background)—no manual GitHub step needed."
            );
        }
        actions: [
            Kirigami.Action {
                visible: !root.engineInstalled && !root.installingEngine
                icon.name: "download"
                text: root.tr("一键下载核心", "Download Core")
                onTriggered: root.installEngine()
            }
        ]
    }

    Kirigami.FormLayout {
        Layout.fillWidth: true

        RowLayout {
            Kirigami.FormData.label: root.tr("创意工坊目录：", "Workshop Directory:")
            Layout.fillWidth: true
            QQC2.TextField {
                Layout.fillWidth: true
                implicitWidth: 180
                text: cfg_WorkshopDir
                placeholderText: root.tr("留空自动查找 Steam 创意工坊 (431960)", "Leave empty to auto-detect Steam Workshop (431960)")
                onTextEdited: cfg_WorkshopDir = text
            }
            QQC2.Button {
                text: root.tr("扫描", "Scan")
                icon.name: "view-refresh"
                onClicked: refreshList()
            }
        }

        QQC2.ComboBox {
            id: wallpaperCombo
            Kirigami.FormData.label: root.tr("选择 Scene 壁纸：", "Select Scene Wallpaper:")
            Layout.fillWidth: true
            implicitWidth: 180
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
            Kirigami.FormData.label: root.tr("壁纸路径 / .pkg：", "Wallpaper Path / .pkg:")
            Layout.fillWidth: true
            QQC2.TextField {
                Layout.fillWidth: true
                implicitWidth: 180
                text: cfg_WallpaperPath
                onEditingFinished: {
                    cfg_WallpaperPath = text;
                    loadWallpaperProps();
                }
            }
            QQC2.Button {
                text: root.tr("读取配置", "Load Config")
                onClicked: loadWallpaperProps()
            }
        }

        Image {
            Kirigami.FormData.label: root.tr("预览：", "Preview:")
            visible: currentPreview !== ""
            source: currentPreview
            Layout.preferredWidth: 280
            Layout.preferredHeight: 158
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
        }

        QQC2.SpinBox {
            Kirigami.FormData.label: root.tr("目标帧率 (FPS)：", "Target Frame Rate (FPS):")
            from: 15
            to: 144
            value: cfg_Fps
            onValueModified: cfg_Fps = value
        }

        QQC2.CheckBox {
            Kirigami.FormData.label: root.tr("音频频谱响应：", "Audio Spectrum:")
            text: root.tr("捕获系统音频 (@DEFAULT_MONITOR@)", "Capture system audio (@DEFAULT_MONITOR@)")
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
            text: root.tr("壁纸属性配置（来自 project.json）", "Wallpaper Properties (from project.json)")
            Layout.fillWidth: true
        }
        QQC2.Button {
            text: root.tr("保存配置", "Save Overrides")
            icon.name: "document-save"
            onClicked: root.saveCurrentProps()
        }
        QQC2.Button {
            text: root.tr("恢复默认", "Reset Defaults")
            icon.name: "edit-undo"
            onClicked: root.resetCurrentProps()
        }
    }

    QQC2.Label {
        visible: propDefs.length === 0
        text: root.tr("当前壁纸未在 project.json 中声明可配置属性。", "This wallpaper defines no configurable properties in project.json.")
        opacity: 0.7
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: Kirigami.Units.mediumSpacing
        visible: propDefs.length > 0

        Repeater {
            model: propDefs

            delegate: Loader {
                id: rowLoader
                required property var modelData
                property var prop: modelData
                Layout.fillWidth: true
                sourceComponent: {
                    switch (modelData.type) {
                    case "bool": return boolComp;
                    case "slider": return sliderComp;
                    case "combo": return comboComp;
                    case "color": return colorComp;
                    case "textinput": return textInputComp;
                    default: return headingComp;
                    }
                }
            }
        }
    }

    Component {
        id: headingComp
        Kirigami.Heading {
            level: 4
            text: prop.label
            wrapMode: Text.Wrap
            Layout.fillWidth: true
            topPadding: Kirigami.Units.smallSpacing
        }
    }

    Component {
        id: boolComp
        RowLayout {
            spacing: Kirigami.Units.smallSpacing
            QQC2.CheckBox {
                id: chk
                checked: Boolean(root.getPropValue(prop.key, prop.value))
                onToggled: root.setPropValue(prop.key, checked)
            }
            QQC2.Label {
                text: prop.label
                wrapMode: Text.Wrap
                Layout.fillWidth: true
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        chk.checked = !chk.checked;
                        root.setPropValue(prop.key, chk.checked);
                    }
                }
            }
        }
    }

    Component {
        id: sliderComp
        ColumnLayout {
            spacing: 2
            property real curVal: Number(root.getPropValue(prop.key, prop.value))
            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing
                QQC2.Label {
                    text: prop.label
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                QQC2.Label {
                    text: isNaN(curVal) ? "0" : curVal.toFixed((prop.step !== undefined && prop.step >= 1) ? 0 : 2)
                    opacity: 0.75
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                }
            }
            QQC2.Slider {
                id: sld
                Layout.fillWidth: true
                implicitWidth: 120
                from: prop.min !== undefined ? prop.min : 0
                to: prop.max !== undefined ? prop.max : 1
                value: isNaN(curVal) ? from : curVal
                onMoved: {
                    var st = (prop.step !== undefined && prop.step > 0) ? prop.step : 0.01;
                    var v = Math.round((value - from) / st) * st + from;
                    v = Math.max(from, Math.min(to, Number(v.toFixed(4))));
                    root.setPropValue(prop.key, v);
                }
            }
        }
    }

    Component {
        id: comboComp
        ColumnLayout {
            spacing: 4
            QQC2.Label {
                text: prop.label
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            QQC2.ComboBox {
                Layout.fillWidth: true
                implicitWidth: 160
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
    }

    Component {
        id: colorComp
        RowLayout {
            spacing: Kirigami.Units.smallSpacing
            QQC2.Label {
                text: prop.label
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            KQuickControls.ColorButton {
                implicitWidth: 72
                Layout.preferredWidth: 72
                Layout.preferredHeight: 28
                color: root.weColorToQColor(String(root.getPropValue(prop.key, prop.value)))
                dialogTitle: prop.label
                onAccepted: root.setPropValue(prop.key, root.qColorToWeString(color))
            }
        }
    }

    Component {
        id: textInputComp
        ColumnLayout {
            spacing: 4
            QQC2.Label {
                text: prop.label
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            QQC2.TextField {
                Layout.fillWidth: true
                implicitWidth: 160
                text: String(root.getPropValue(prop.key, prop.value || ""))
                onEditingFinished: root.setPropValue(prop.key, text)
            }
        }
    }

    Kirigami.Separator {
        Layout.fillWidth: true
    }

    QQC2.CheckBox {
        id: showRawCheck
        text: root.tr("显示 / 手动编辑配置 JSON", "Show / Edit Raw JSON Overrides")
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
