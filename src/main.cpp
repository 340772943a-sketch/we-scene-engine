#include "audio_fft.hpp"
#include "renderer.hpp"
#include "scene.hpp"

#ifdef WE_HAVE_LAYERSHELLQT
#include <LayerShellQt/Window>
#endif
#include <QApplication>
#include <QCursor>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLWidget>
#include <QProcess>
#include <QScreen>
#include <QStandardPaths>
#include <QSurfaceFormat>
#include <QTimer>
#include <QWindow>

#include <atomic>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <thread>

#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

std::atomic<bool> gStopRequested{false};
void handleSignal(int) { gStopRequested.store(true); }

bool writeBmpAtomic(const fs::path& dir, int w, int h, const uint8_t* bgrBottomUp) {
    uint32_t rowBytes = (uint32_t)w * 3u;
    uint32_t imgBytes = rowBytes * (uint32_t)h;
    uint32_t fileBytes = 54u + imgBytes;

    uint8_t hdr[54] = {};
    hdr[0] = 'B'; hdr[1] = 'M';
    std::memcpy(hdr + 2, &fileBytes, 4);
    uint32_t pixOff = 54;
    std::memcpy(hdr + 10, &pixOff, 4);
    uint32_t dibSize = 40;
    std::memcpy(hdr + 14, &dibSize, 4);
    int32_t bw = w, bh = h;
    std::memcpy(hdr + 18, &bw, 4);
    std::memcpy(hdr + 22, &bh, 4);
    uint16_t planes = 1, bpp = 24;
    std::memcpy(hdr + 26, &planes, 2);
    std::memcpy(hdr + 28, &bpp, 2);
    std::memcpy(hdr + 34, &imgBytes, 4);

    fs::path tmpPath = dir / "frame.tmp.bmp";
    fs::path dstPath = dir / "frame.bmp";
    std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs.write(reinterpret_cast<const char*>(hdr), 54);
    ofs.write(reinterpret_cast<const char*>(bgrBottomUp), imgBytes);
    ofs.close();
    if (!ofs) return false;

    std::error_code ec;
    fs::rename(tmpPath, dstPath, ec);
    return !ec;
}

class LoopbackMouseReceiver {
public:
    ~LoopbackMouseReceiver() { stop(); }

    bool start(int port) {
        stop();
        if (port <= 0 || port > 65535) return false;
        int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return false;
        int opt = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        int flags = ::fcntl(fd, F_GETFL, 0);
        if (flags >= 0) ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons((uint16_t)port);
        if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0 || ::listen(fd, 16) < 0) {
            ::close(fd);
            return false;
        }
        listenFd_ = fd;
        return true;
    }

    void poll(float& outX, float& outY, bool& outDown) {
        if (listenFd_ < 0) return;
        for (int iter = 0; iter < 32; ++iter) {
            int cfd = ::accept(listenFd_, nullptr, nullptr);
            if (cfd < 0) break;

            timeval tv{};
            tv.tv_usec = 5000;
            ::setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

            char buf[512];
            ssize_t n = ::recv(cfd, buf, sizeof(buf) - 1, 0);
            if (n > 0) {
                buf[n] = '\0';
                if (const char* px = std::strstr(buf, "x=")) {
                    float v = std::strtof(px + 2, nullptr);
                    if (std::isfinite(v)) outX = std::clamp(v, 0.0f, 1.0f);
                }
                if (const char* py = std::strstr(buf, "y=")) {
                    float v = std::strtof(py + 2, nullptr);
                    if (std::isfinite(v)) outY = std::clamp(v, 0.0f, 1.0f);
                }
                if (const char* pd = std::strstr(buf, "d=")) {
                    outDown = (std::atoi(pd + 2) != 0);
                }
            }
            static constexpr const char kResp[] =
                "HTTP/1.1 204 No Content\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n";
            (void)::send(cfd, kResp, sizeof(kResp) - 1, MSG_NOSIGNAL);
            ::close(cfd);
        }
    }

    void stop() {
        if (listenFd_ >= 0) {
            ::close(listenFd_);
            listenFd_ = -1;
        }
    }

private:
    int listenFd_ = -1;
};

int runOffscreenMode(
    const we::SceneData& scene,
    const std::string& shmDir,
    int width,
    int height,
    int targetFps,
    bool enableAudio,
    int mousePort)
{
    std::signal(SIGTERM, handleSignal);
    std::signal(SIGINT, handleSignal);

    // Ensure width is a multiple of 4 so BMP rows need zero padding
    width = std::max(64, (width + 3) & ~3);
    height = std::max(64, height);
    targetFps = std::clamp(targetFps, 1, 144);

    fs::path outDir(shmDir);
    std::error_code ec;
    fs::create_directories(outDir, ec);

    QSurfaceFormat fmt = QSurfaceFormat::defaultFormat();
    QOffscreenSurface surface;
    surface.setFormat(fmt);
    surface.create();
    if (!surface.isValid()) {
        std::cerr << "[Offscreen] Failed to create QOffscreenSurface\n";
        return 1;
    }

    QOpenGLContext ctx;
    ctx.setFormat(fmt);
    if (!ctx.create() || !ctx.makeCurrent(&surface)) {
        std::cerr << "[Offscreen] Failed to create OpenGL context\n";
        return 1;
    }

    QOpenGLFunctions_3_3_Core gl;
    if (!gl.initializeOpenGLFunctions()) {
        std::cerr << "[Offscreen] Failed to initialize OpenGL 3.3 functions\n";
        return 1;
    }
    std::cout << "[Offscreen] " << gl.glGetString(GL_RENDERER)
              << " | " << width << "x" << height << " @ " << targetFps << "fps -> " << outDir << "\n";

    we::SceneRenderer renderer;
    renderer.init(&gl, scene);
    renderer.resize(&gl, width, height);

    GLuint outFbo = 0, outTex = 0;
    gl.glGenTextures(1, &outTex);
    gl.glBindTexture(GL_TEXTURE_2D, outTex);
    gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl.glGenFramebuffers(1, &outFbo);
    gl.glBindFramebuffer(GL_FRAMEBUFFER, outFbo);
    gl.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, outTex, 0);

    we::AudioCapture audio;
    if (enableAudio) audio.start();

    LoopbackMouseReceiver mouseRx;
    if (mousePort > 0) {
        if (mouseRx.start(mousePort)) {
            std::cout << "[Offscreen] Listening for pointer events on 127.0.0.1:" << mousePort << "\n";
        } else {
            std::cerr << "[Offscreen] Warning: failed to bind mouse port " << mousePort << "\n";
        }
    }

    float pointerX = 0.5f;
    float pointerY = 0.5f;
    bool pointerDown = false;

    std::vector<uint8_t> bgrBuf((size_t)width * (size_t)height * 3u);
    QElapsedTimer timer;
    timer.start();
    qint64 lastNs = timer.nsecsElapsed();
    const double frameDurSec = 1.0 / (double)targetFps;

    while (!gStopRequested.load()) {
        qint64 frameStartNs = timer.nsecsElapsed();
        double dt = (frameStartNs - lastNs) * 1e-9;
        lastNs = frameStartNs;
        if (dt <= 0.0 || dt > 0.25) dt = frameDurSec;

        mouseRx.poll(pointerX, pointerY, pointerDown);

        auto spectrum = audio.snapshot();
        renderer.render(&gl, dt, spectrum, pointerX, pointerY, outFbo, pointerDown);

        gl.glBindFramebuffer(GL_FRAMEBUFFER, outFbo);
        gl.glPixelStorei(GL_PACK_ALIGNMENT, 4);
        gl.glReadPixels(0, 0, width, height, GL_BGR, GL_UNSIGNED_BYTE, bgrBuf.data());
        writeBmpAtomic(outDir, width, height, bgrBuf.data());

        double spentSec = (timer.nsecsElapsed() - frameStartNs) * 1e-9;
        double sleepSec = frameDurSec - spentSec;
        if (sleepSec > 0.001) {
            std::this_thread::sleep_for(std::chrono::duration<double>(sleepSec));
        }
    }

    audio.stop();
    gl.glDeleteFramebuffers(1, &outFbo);
    gl.glDeleteTextures(1, &outTex);
    renderer.shutdown(&gl);
    ctx.doneCurrent();
    surface.destroy();
    return 0;
}

std::string expandHome(const std::string& p) {
    if (!p.empty() && p[0] == '~') {
        const char* home = std::getenv("HOME");
        if (home) return std::string(home) + p.substr(1);
    }
    return p;
}

std::string findDefaultRepkg() {
    if (const char* envBin = std::getenv("WE_REPKG_BIN"); envBin && *envBin) {
        return expandHome(envBin);
    }
    for (const char* name : {"RePKG", "repkg"}) {
        QString found = QStandardPaths::findExecutable(QString::fromUtf8(name));
        if (!found.isEmpty()) {
            return found.toStdString();
        }
    }
    return expandHome("~/repkg/RePKG/bin/Release/net8.0/RePKG");
}

fs::path resolveOrUnpackScene(const fs::path& inputPath, const std::string& repkgBin) {
    if (fs::is_directory(inputPath) && fs::exists(inputPath / "scene.json")) {
        return inputPath;
    }

    fs::path pkgFile;
    if (fs::is_regular_file(inputPath) && inputPath.extension() == ".pkg") {
        pkgFile = inputPath;
    } else if (fs::is_directory(inputPath) && fs::exists(inputPath / "scene.pkg")) {
        pkgFile = inputPath / "scene.pkg";
    } else {
        return {};
    }

    // Cache directory based on hash of canonical pkg path
    auto canon = fs::weakly_canonical(pkgFile).string();
    size_t h = std::hash<std::string>{}(canon);
    const char* home = std::getenv("HOME");
    fs::path cacheDir = fs::path(home ? home : "/tmp") / ".cache" / "we-scene-engine" / std::to_string(h);

    if (fs::exists(cacheDir / "scene.json")) {
        fs::path projSrc = pkgFile.parent_path() / "project.json";
        if (fs::exists(projSrc) && !fs::exists(cacheDir / "project.json")) {
            std::error_code ec;
            fs::copy_file(projSrc, cacheDir / "project.json", fs::copy_options::overwrite_existing, ec);
        }
        std::cout << "[RePKG] Using cached unpack: " << cacheDir << "\n";
        return cacheDir;
    }

    fs::create_directories(cacheDir);
    std::cout << "[RePKG] Extracting " << pkgFile << " -> " << cacheDir << "\n";

    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.start(QString::fromStdString(repkgBin), {
        "extract",
        QString::fromStdString(pkgFile.string()),
        "-o", QString::fromStdString(cacheDir.string()),
        "--overwrite"
    });
    if (!proc.waitForFinished(120000) || proc.exitCode() != 0) {
        std::cerr << "[RePKG] Extraction failed:\n" << proc.readAll().toStdString() << "\n";
        return {};
    }
    if (!fs::exists(cacheDir / "scene.json")) {
        std::cerr << "[RePKG] Extraction finished but scene.json not found in " << cacheDir << "\n";
        return {};
    }
    // Copy project.json alongside cached scene.json so default user properties are available
    fs::path projSrc = pkgFile.parent_path() / "project.json";
    if (fs::exists(projSrc)) {
        std::error_code ec;
        fs::copy_file(projSrc, cacheDir / "project.json", fs::copy_options::overwrite_existing, ec);
    }
    return cacheDir;
}

class WallpaperWindow : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
public:
    WallpaperWindow(const we::SceneData& scene, int targetFps, bool enableAudio, const std::string& screenshotPath)
        : QOpenGLWidget(nullptr),
          scene_(scene), targetFps_(std::max(1, targetFps)), enableAudio_(enableAudio), screenshotPath_(screenshotPath) {
        setAttribute(Qt::WA_OpaquePaintEvent);
        setAttribute(Qt::WA_NoSystemBackground);
        setMouseTracking(true);
    }

    ~WallpaperWindow() override {
        if (context() && context()->isValid()) {
            makeCurrent();
            renderer_.shutdown(this);
            doneCurrent();
        }
        audio_.stop();
    }

protected:
    void initializeGL() override {
        initializeOpenGLFunctions();
        std::cout << "[GL] " << glGetString(GL_RENDERER) << " | OpenGL " << glGetString(GL_VERSION) << "\n";

        renderer_.init(this, scene_);
        qreal dpr = devicePixelRatioF();
        renderer_.resize(this, int(width() * dpr), int(height() * dpr));

        if (enableAudio_) {
            audio_.start();
        }

        elapsed_.start();
        lastNsec_ = elapsed_.nsecsElapsed();

        connect(&timer_, &QTimer::timeout, this, QOverload<>::of(&QOpenGLWidget::update));
        timer_.start(std::max(1, 1000 / targetFps_));
    }

    void resizeGL(int w, int h) override {
        qreal dpr = devicePixelRatioF();
        renderer_.resize(this, int(w * dpr), int(h * dpr));
    }

    void paintGL() override {
        qint64 now = elapsed_.nsecsElapsed();
        double dt = (now - lastNsec_) * 1e-9;
        lastNsec_ = now;
        if (dt <= 0.0 || dt > 0.25) dt = 1.0 / targetFps_;

        // Normalized cursor position [0..1]
        QPoint gp = QCursor::pos();
        QPoint lp = mapFromGlobal(gp);
        float px = std::clamp((float)lp.x() / std::max(1, width()), 0.0f, 1.0f);
        float py = std::clamp(1.0f - (float)lp.y() / std::max(1, height()), 0.0f, 1.0f);

        auto spectrum = audio_.snapshot();
        renderer_.render(this, dt, spectrum, px, py, defaultFramebufferObject(), leftDown_);

        ++frameCount_;
        if (!screenshotPath_.empty() && frameCount_ >= 10) {
            qreal dpr = devicePixelRatioF();
            int pw = std::max(1, int(width() * dpr));
            int ph = std::max(1, int(height() * dpr));
            std::vector<uint8_t> pixels(pw * ph * 4);
            glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, pw, ph, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            QImage img(pixels.data(), pw, ph, pw * 4, QImage::Format_RGBA8888);
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
            QImage outImg = img.flipped(Qt::Vertical);
#else
            QImage outImg = img.mirrored(false, true);
#endif
            if (outImg.save(QString::fromStdString(screenshotPath_))) {
                std::cout << "[Screenshot] Saved to " << screenshotPath_ << " (" << pw << "x" << ph << ")\n";
            } else {
                std::cerr << "[Screenshot] Failed to save " << screenshotPath_ << "\n";
            }
            timer_.stop();
            QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        }
    }

    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) leftDown_ = true;
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) leftDown_ = false;
    }

    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_Q) {
            qApp->quit();
        }
    }

private:
    we::SceneData scene_;
    we::SceneRenderer renderer_;
    we::AudioCapture audio_;
    QTimer timer_;
    QElapsedTimer elapsed_;
    qint64 lastNsec_ = 0;
    int targetFps_ = 60;
    bool enableAudio_ = true;
    bool leftDown_ = false;
    std::string screenshotPath_;
    int frameCount_ = 0;
};

void printUsage(const char* argv0) {
    std::cout << "Usage: " << argv0 << " <scene_dir_or_pkg> [options]\n"
              << "Options:\n"
              << "  --desktop            Run as standalone Wayland desktop background (LayerShellQt)\n"
              << "  --offscreen <dir>    Render headless into <dir>/frame.bmp for KDE WallpaperItem\n"
              << "  --mouse-port <port>  Listen on 127.0.0.1:<port> for pointer events in --offscreen mode\n"
              << "  --width <W>          Offscreen render width (default: 1920)\n"
              << "  --height <H>         Offscreen render height (default: 1080)\n"
              << "  --window             Run in a normal preview window (default)\n"
              << "  --screen <name>      Target screen name in --desktop mode (e.g. DP-1, eDP-1)\n"
              << "  --fps <N>            Target frame rate (default: 60)\n"
              << "  --no-audio           Disable PulseAudio/PipeWire FFT audio capture\n"
              << "  --props <json|file>  JSON file or inline JSON object overriding project.json properties\n"
              << "  --repkg <path>       Path to RePKG executable (default: $WE_REPKG_BIN, RePKG in PATH, or ~/repkg/...)\n"
              << "  --screenshot <png>   Render 10 frames, save screenshot, and exit\n";
}

} // namespace

int main(int argc, char* argv[]) {
    QSurfaceFormat fmt;
    fmt.setRenderableType(QSurfaceFormat::OpenGL);
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setAlphaBufferSize(0);
    fmt.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
    fmt.setSwapInterval(1);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);

    if (argc < 2) {
        printUsage(argv[0]);
        return 1;
    }

    std::string inputArg;
    bool desktopMode = false;
    std::string offscreenDir;
    int offWidth = 1920;
    int offHeight = 1080;
    int mousePort = 0;
    std::string screenName;
    int fps = 60;
    bool enableAudio = true;
    std::string repkgBin = findDefaultRepkg();
    std::string screenshotPath;
    std::string propsArg;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--help" || a == "-h") {
            printUsage(argv[0]);
            return 0;
        } else if (a == "--desktop") {
            desktopMode = true;
        } else if (a == "--offscreen" && i + 1 < argc) {
            offscreenDir = expandHome(argv[++i]);
        } else if (a == "--mouse-port" && i + 1 < argc) {
            mousePort = std::atoi(argv[++i]);
        } else if (a == "--width" && i + 1 < argc) {
            offWidth = std::atoi(argv[++i]);
        } else if (a == "--height" && i + 1 < argc) {
            offHeight = std::atoi(argv[++i]);
        } else if (a == "--window") {
            desktopMode = false;
        } else if (a == "--no-audio") {
            enableAudio = false;
        } else if (a == "--screen" && i + 1 < argc) {
            screenName = argv[++i];
        } else if (a == "--fps" && i + 1 < argc) {
            fps = std::atoi(argv[++i]);
        } else if (a == "--props" && i + 1 < argc) {
            propsArg = argv[++i];
        } else if (a == "--repkg" && i + 1 < argc) {
            repkgBin = expandHome(argv[++i]);
        } else if (a == "--screenshot" && i + 1 < argc) {
            screenshotPath = argv[++i];
        } else if (inputArg.empty() && a[0] != '-') {
            inputArg = expandHome(a);
        }
    }

    if (inputArg.empty()) {
        printUsage(argv[0]);
        return 1;
    }

    fs::path sceneDir = resolveOrUnpackScene(inputArg, repkgBin);
    if (sceneDir.empty()) {
        std::cerr << "[Error] Could not find or unpack scene from: " << inputArg << "\n";
        return 1;
    }

    nlohmann::json propOverrides = nlohmann::json::object();
    if (!propsArg.empty()) {
        std::string expanded = expandHome(propsArg);
        if (fs::exists(expanded) && fs::is_regular_file(expanded)) {
            std::ifstream pfs(expanded);
            try { pfs >> propOverrides; } catch (...) {
                std::cerr << "[Warning] Failed to parse --props JSON file: " << expanded << "\n";
            }
        } else {
            try { propOverrides = nlohmann::json::parse(propsArg); } catch (...) {
                std::cerr << "[Warning] Failed to parse inline --props JSON\n";
            }
        }
        if (propOverrides.is_object() && !propOverrides.empty()) {
            std::cout << "[Props] Loaded " << propOverrides.size() << " property override(s)\n";
        }
    }

    we::SceneData scene;
    std::string err;
    if (!we::loadScene(sceneDir, scene, err, propOverrides)) {
        std::cerr << "[Error] " << err << "\n";
        return 1;
    }

    std::cout << "[Scene] Loaded " << sceneDir << " (" << scene.general.orthoWidth << "x" << scene.general.orthoHeight
              << ", " << scene.images.size() << " image(s), " << scene.particles.size() << " particle system(s))\n";

    if (!offscreenDir.empty()) {
        return runOffscreenMode(scene, offscreenDir, offWidth, offHeight, fps, enableAudio, mousePort);
    }

    WallpaperWindow win(scene, fps, enableAudio, screenshotPath);
    win.setWindowTitle("WE Scene Engine");

    if (desktopMode) {
        QScreen* targetScreen = QGuiApplication::primaryScreen();
        if (!screenName.empty()) {
            for (QScreen* sc : QGuiApplication::screens()) {
                if (sc->name().toStdString() == screenName) {
                    targetScreen = sc;
                    break;
                }
            }
        }
        win.setWindowFlags(Qt::FramelessWindowHint);
        if (targetScreen) {
            win.setGeometry(targetScreen->geometry());
        }
        win.winId(); // force native QWindow creation before LayerShellQt
        if (QWindow* wh = win.windowHandle()) {
            if (targetScreen) wh->setScreen(targetScreen);
#ifdef WE_HAVE_LAYERSHELLQT
            if (auto* layerWin = LayerShellQt::Window::get(wh)) {
                layerWin->setLayer(LayerShellQt::Window::LayerBackground);
                layerWin->setAnchors(LayerShellQt::Window::Anchors(
                    LayerShellQt::Window::AnchorTop |
                    LayerShellQt::Window::AnchorBottom |
                    LayerShellQt::Window::AnchorLeft |
                    LayerShellQt::Window::AnchorRight));
                layerWin->setExclusiveZone(-1);
                layerWin->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
                layerWin->setScope(QStringLiteral("wallpaper"));
            }
#endif
        }
        win.showFullScreen();
    } else {
        win.resize(1280, 720);
        win.show();
    }

    return app.exec();
}
