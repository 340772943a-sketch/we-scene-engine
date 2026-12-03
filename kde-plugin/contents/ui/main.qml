import QtQuick
import QtQuick.Window
import org.kde.plasma.plasmoid
import org.kde.plasma.plasma5support as Plasma5Support

WallpaperItem {
    id: root

    readonly property string helperScript: {
        var u = Qt.resolvedUrl("../scripts/we-scene-helper.py").toString();
        return u.startsWith("file://") ? decodeURIComponent(u.slice(7)) : u;
    }

    readonly property string screenName: (typeof Screen !== "undefined" && Screen.name) ? Screen.name : "default"
    readonly property string safeScreen: screenName.replace(/[^A-Za-z0-9_-]/g, "_")
    readonly property string shmDirPath: "/dev/shm/we-scene-" + safeScreen
    property string offscreenFormat: "ppm"
    property int ppmErrorCount: 0
    readonly property string shmFrameUrl: "file://" + shmDirPath + "/frame." + offscreenFormat
    property var shmView: null
    property bool usingShm: false
    property bool fallbackArmed: false
    readonly property int mousePort: {
        var h = 0;
        for (var i = 0; i < safeScreen.length; ++i) {
            h = ((h * 31) + safeScreen.charCodeAt(i)) & 0x7fffffff;
        }
        return 49152 + (h % 10000);
    }

    property int frameTick: 0
    property bool frontIsA: true
    property bool loadingBack: false
    property real lastSentX: -1
    property real lastSentY: -1
    property int lastSentDown: -1
    property double lastSendMs: 0

    function sendPointer(nx, ny, down, force) {
        var now = Date.now();
        if (!force && (now - lastSendMs) < 30) return;
        var cx = Math.max(0, Math.min(1, nx));
        var cy = Math.max(0, Math.min(1, ny));
        var d = down ? 1 : 0;
        if (!force && Math.abs(cx - lastSentX) < 0.002 && Math.abs(cy - lastSentY) < 0.002 && d === lastSentDown) return;
        lastSentX = cx;
        lastSentY = cy;
        lastSentDown = d;
        lastSendMs = now;
        var xhr = new XMLHttpRequest();
        xhr.open("GET", "http://127.0.0.1:" + root.mousePort + "/m?x=" + cx.toFixed(4) + "&y=" + cy.toFixed(4) + "&d=" + d);
        xhr.send();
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

    function previewSource() {
        var p = root.configuration.WallpaperPath || "";
        if (!p) return "";
        return "file://" + p + "/preview.jpg";
    }

    // Static preview shown instantly until first live frame arrives
    Image {
        id: previewImg
        anchors.fill: parent
        source: root.previewSource()
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        z: 0
        onStatusChanged: {
            if (status === Image.Error) {
                var cur = source.toString();
                var wp = root.configuration.WallpaperPath || "";
                if (cur.endsWith(".jpg")) {
                    source = "file://" + wp + "/preview.png";
                } else if (cur.endsWith(".png")) {
                    source = "file://" + wp + "/preview.gif";
                }
            }
        }
    }

    // Double-buffered live frames rendered natively inside WallpaperItem
    // (never intercepts desktop right-click menu or desktop icons!)
    Image {
        id: bufA
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        visible: !root.usingShm
        cache: false
        asynchronous: true
        z: root.frontIsA ? 2 : 1
        onStatusChanged: {
            if (!root.frontIsA && status === Image.Ready) {
                root.frontIsA = true;
                root.loadingBack = false;
                root.ppmErrorCount = 0;
            } else if (!root.frontIsA && status === Image.Error) {
                if (root.offscreenFormat === "ppm") {
                    root.ppmErrorCount += 1;
                    if (root.ppmErrorCount > 120) root.offscreenFormat = "bmp";
                }
                root.loadingBack = false;
            }
        }
    }

    Image {
        id: bufB
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        visible: !root.usingShm
        cache: false
        asynchronous: true
        z: root.frontIsA ? 1 : 2
        onStatusChanged: {
            if (root.frontIsA && status === Image.Ready) {
                root.frontIsA = false;
                root.loadingBack = false;
                root.ppmErrorCount = 0;
            } else if (root.frontIsA && status === Image.Error) {
                if (root.offscreenFormat === "ppm") {
                    root.ppmErrorCount += 1;
                    if (root.ppmErrorCount > 120) root.offscreenFormat = "bmp";
                }
                root.loadingBack = false;
            }
        }
    }

    // Passive full-desktop pointer observer mounted on DesktopView's Window.contentItem
    // above FolderView so hover & left-drag cover 100% of the desktop without ever
    // intercepting FolderView icons, selection, or the right-click context menu.
    Item {
        id: pointerOverlay
        parent: root.Window.contentItem ? root.Window.contentItem : root
        x: 0
        y: 0
        width: parent ? parent.width : root.width
        height: parent ? parent.height : root.height
        z: 999999

        HoverHandler {
            id: hoverHandler
            blocking: false
            onPointChanged: {
                if (pointerOverlay.width > 0 && pointerOverlay.height > 0) {
                    root.sendPointer(point.position.x / pointerOverlay.width,
                                     1.0 - point.position.y / pointerOverlay.height,
                                     leftPressHandler.active, false);
                }
            }
        }

        PointHandler {
            id: leftPressHandler
            acceptedButtons: Qt.LeftButton
            grabPermissions: PointerHandler.TakeOverForbidden
            onActiveChanged: {
                if (pointerOverlay.width > 0 && pointerOverlay.height > 0) {
                    var px = active ? point.position.x : hoverHandler.point.position.x;
                    var py = active ? point.position.y : hoverHandler.point.position.y;
                    root.sendPointer(px / pointerOverlay.width,
                                     1.0 - py / pointerOverlay.height,
                                     active, true);
                }
            }
            onPointChanged: {
                if (active && pointerOverlay.width > 0 && pointerOverlay.height > 0) {
                    root.sendPointer(point.position.x / pointerOverlay.width,
                                     1.0 - point.position.y / pointerOverlay.height,
                                     true, false);
                }
            }
        }
    }

    Timer {
        id: frameTimer
        interval: Math.max(16, Math.round(1000 / Math.max(1, root.configuration.Fps || 30)))
        repeat: true
        running: root.visible && !root.usingShm && (root.shmView === null || root.fallbackArmed)
        onTriggered: {
            if (root.loadingBack) return;
            root.loadingBack = true;
            root.frameTick += 1;
            var url = root.shmFrameUrl + "?t=" + root.frameTick;
            if (root.frontIsA) {
                bufB.source = url;
            } else {
                bufA.source = url;
            }
        }
    }

    Timer {
        id: fallbackGraceTimer
        interval: 4000
        repeat: false
        onTriggered: root.fallbackArmed = true
    }

    Connections {
        target: root.shmView
        enabled: root.shmView !== null
        function onActiveChanged() {
            root.usingShm = Boolean(root.shmView && root.shmView.active);
        }
    }

    Plasma5Support.DataSource {
        id: execSource
        engine: "executable"
        connectedSources: []
        onNewData: function(sourceName, data) {
            disconnectSource(sourceName);
        }
        function run(cmd) {
            connectSource(cmd);
        }
    }

    Timer {
        id: restartTimer
        interval: 200
        repeat: false
        onTriggered: root.launchEngine()
    }

    function launchEngine() {
        var wp = root.configuration.WallpaperPath || "";
        if (!wp) return;
        var fps = root.configuration.Fps || 30;
        var audio = root.configuration.EnableAudio ? "1" : "0";
        var props = root.configuration.PropsJson || "{}";
        var propsB64 = toAsciiJsonB64(props);
        var dpr = (typeof Screen !== "undefined" && Screen.devicePixelRatio > 0) ? Screen.devicePixelRatio : 1.0;
        var scrW = (typeof Screen !== "undefined" && Screen.width > 0) ? Screen.width : root.width;
        var scrH = (typeof Screen !== "undefined" && Screen.height > 0) ? Screen.height : root.height;
        var w = Math.max(320, Math.min(3840, Math.round((scrW > 0 ? scrW : 1920) * dpr)));
        var h = Math.max(240, Math.min(2160, Math.round((scrH > 0 ? scrH : 1080) * dpr)));
        var cmd = "python3 " + shellQuote(helperScript)
            + " --start " + shellQuote(wp)
            + " " + fps
            + " " + audio
            + " " + shellQuote(propsB64)
            + " " + shellQuote(screenName)
            + " " + w
            + " " + h
            + " " + root.mousePort;
        execSource.run(cmd);
    }

    function initShmView() {
        if (shmView) return;
        try {
            var qmlStr = 'import QtQuick; import com.we.sceneengine 1.0; '
                + 'ShmFrameItem { anchors.fill: parent; z: 3; }';
            var item = Qt.createQmlObject(qmlStr, root, "weShmView");
            if (item) {
                item.shmDir = Qt.binding(function() { return root.shmDirPath; });
                item.fps = Qt.binding(function() { return Math.max(1, root.configuration.Fps || 30); });
                item.running = Qt.binding(function() { return root.visible; });
                shmView = item;
                root.usingShm = Boolean(item.active);
                fallbackGraceTimer.restart();
            } else {
                root.fallbackArmed = true;
            }
        } catch (e) {
            shmView = null;
            root.fallbackArmed = true;
        }
    }

    Connections {
        target: root.configuration
        function onValueChanged() {
            restartTimer.restart();
        }
    }

    Component.onCompleted: {
        initShmView();
        restartTimer.restart();
    }

    Component.onDestruction: {
        if (shmView) {
            shmView.running = false;
            shmView.destroy();
            shmView = null;
        }
        pointerOverlay.parent = root;
        frameTimer.stop();
        execSource.run("python3 " + shellQuote(helperScript) + " --stop " + shellQuote(screenName));
    }
}
