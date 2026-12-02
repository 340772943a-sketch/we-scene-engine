import QtQuick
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
    readonly property string shmFrameUrl: "file:///dev/shm/we-scene-" + safeScreen + "/frame.bmp"

    property int frameTick: 0
    property bool frontIsA: true
    property bool loadingBack: false

    function shellQuote(s) {
        return "'" + String(s).replace(/'/g, "'\\''") + "'";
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
            if (status === Image.Error && source.toString().endsWith(".jpg")) {
                source = "file://" + (root.configuration.WallpaperPath || "") + "/preview.png";
            }
        }
    }

    // Double-buffered live frames rendered natively inside WallpaperItem
    // (never intercepts desktop right-click menu or desktop icons!)
    Image {
        id: bufA
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        cache: false
        asynchronous: true
        z: root.frontIsA ? 2 : 1
        onStatusChanged: {
            if (!root.frontIsA && status === Image.Ready) {
                root.frontIsA = true;
                root.loadingBack = false;
            } else if (!root.frontIsA && status === Image.Error) {
                root.loadingBack = false;
            }
        }
    }

    Image {
        id: bufB
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        cache: false
        asynchronous: true
        z: root.frontIsA ? 1 : 2
        onStatusChanged: {
            if (root.frontIsA && status === Image.Ready) {
                root.frontIsA = false;
                root.loadingBack = false;
            } else if (root.frontIsA && status === Image.Error) {
                root.loadingBack = false;
            }
        }
    }

    Timer {
        id: frameTimer
        interval: Math.max(16, Math.round(1000 / Math.max(1, root.configuration.Fps || 30)))
        repeat: true
        running: true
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
        var propsB64 = Qt.btoa(unescape(encodeURIComponent(props)));
        var w = Math.max(320, Math.min(1920, Math.round(root.width > 0 ? root.width : 1920)));
        var h = Math.max(240, Math.min(1080, Math.round(root.height > 0 ? root.height : 1080)));
        var cmd = "python3 " + shellQuote(helperScript)
            + " --start " + shellQuote(wp)
            + " " + fps
            + " " + audio
            + " " + shellQuote(propsB64)
            + " " + shellQuote(screenName)
            + " " + w
            + " " + h;
        execSource.run(cmd);
    }

    Connections {
        target: root.configuration
        function onValueChanged() {
            restartTimer.restart();
        }
    }

    Component.onCompleted: {
        restartTimer.restart();
    }

    Component.onDestruction: {
        frameTimer.stop();
        execSource.run("python3 " + shellQuote(helperScript) + " --stop " + shellQuote(screenName));
    }
}
