#include "shm_frame.hpp"

#include <QImage>
#include <QMetaObject>
#include <QQmlExtensionPlugin>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGTexture>
#include <QSGTextureMaterial>
#include <QTimer>
#include <QtQml/qqml.h>

#include <atomic>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

class ShmQuadNode final : public QSGGeometryNode {
public:
    ShmQuadNode()
        : geom_(QSGGeometry::defaultAttributes_TexturedPoint2D(), 4)
    {
        geom_.setDrawingMode(QSGGeometry::DrawTriangleStrip);
        setGeometry(&geom_);
        setMaterial(&mat_);
        setFlag(QSGNode::OwnsGeometry, false);
        setFlag(QSGNode::OwnsMaterial, false);
    }

    ~ShmQuadNode() override {
        delete tex_;
        tex_ = nullptr;
    }

    void replaceTexture(QSGTexture* next) {
        if (tex_ == next) return;
        delete tex_;
        tex_ = next;
        mat_.setTexture(tex_);
        markDirty(QSGNode::DirtyMaterial);
    }

    QSGGeometry* quadGeometry() { return &geom_; }
    bool hasTexture() const { return tex_ != nullptr; }

private:
    QSGGeometry geom_;
    QSGTextureMaterial mat_;
    QSGTexture* tex_ = nullptr;
};

class ShmFrameItem : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QString shmDir READ shmDir WRITE setShmDir NOTIFY shmDirChanged)
    Q_PROPERTY(int fps READ fps WRITE setFps NOTIFY fpsChanged)
    Q_PROPERTY(bool running READ running WRITE setRunning NOTIFY runningChanged)
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)

public:
    explicit ShmFrameItem(QQuickItem* parent = nullptr)
        : QQuickItem(parent)
    {
        setFlag(ItemHasContents, true);
        pollTimer_.setTimerType(Qt::PreciseTimer);
        connect(&pollTimer_, &QTimer::timeout, this, &ShmFrameItem::onPoll);
        updateTimerInterval();
    }

    ~ShmFrameItem() override {
        pollTimer_.stop();
        unmapShm();
    }

    QString shmDir() const { return shmDir_; }
    void setShmDir(const QString& dir) {
        if (shmDir_ == dir) return;
        shmDir_ = dir;
        shmName_ = shmDir_.isEmpty() ? std::string() : we::shmNameFromDir(shmDir_.toStdString());
        shmDevPath_ = shmName_.empty() ? std::string() : ("/dev/shm" + shmName_);
        unmapShm();
        setActiveState(false);
        updateTimerInterval();
        emit shmDirChanged();
        onPoll();
    }

    int fps() const { return fps_; }
    void setFps(int f) {
        int clamped = qBound(1, f, 144);
        if (fps_ == clamped) return;
        fps_ = clamped;
        updateTimerInterval();
        emit fpsChanged();
    }

    bool running() const { return running_; }
    void setRunning(bool r) {
        if (running_ == r) return;
        running_ = r;
        updateTimerInterval();
        emit runningChanged();
    }

    bool active() const { return active_; }

signals:
    void shmDirChanged();
    void fpsChanged();
    void runningChanged();
    void activeChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) override {
        auto* hdr = static_cast<we::WeShmHeader*>(mapPtr_);
        if (!hdr || !window() || width() <= 0.0 || height() <= 0.0) {
            return oldNode;
        }
        if (hdr->magic.load(std::memory_order_acquire) != we::kWeShmMagic ||
            hdr->width == 0 || hdr->height == 0) {
            return oldNode;
        }

        const uint64_t curSeq = hdr->writeSeq.load(std::memory_order_acquire);
        auto* node = static_cast<ShmQuadNode*>(oldNode);
        if (!node && curSeq == 0) {
            return nullptr;
        }
        if (!node) {
            node = new ShmQuadNode();
        }

        if (curSeq > 0 && (curSeq != lastRenderedSeq_.load(std::memory_order_relaxed) || !node->hasTexture())) {
            uint32_t slot = hdr->publishedSlot.load(std::memory_order_acquire);
            if (slot < we::kWeShmSlotCount) {
                hdr->readingSlot.store(slot, std::memory_order_seq_cst);
                slot = hdr->publishedSlot.load(std::memory_order_acquire);
                hdr->readingSlot.store(slot, std::memory_order_seq_cst);
                QImage owned;
                if (slot < we::kWeShmSlotCount) {
                    const uint8_t* ptr = static_cast<const uint8_t*>(mapPtr_) +
                                         sizeof(we::WeShmHeader) +
                                         (uint64_t)slot * hdr->slotBytes;
                    QImage img(ptr, (int)hdr->width, (int)hdr->height, (int)hdr->stride,
                               QImage::Format_RGBA8888_Premultiplied);
                    // Deep-copy into Qt-owned memory so delayed RHI texture upload can never dangle on munmap()
                    owned = img.copy();
                }
                hdr->readingSlot.store(we::kWeShmInvalidSlot, std::memory_order_release);
                if (!owned.isNull()) {
                    QSGTexture* tex = window()->createTextureFromImage(owned, QQuickWindow::TextureIsOpaque);
                    if (tex) {
                        tex->setFiltering(QSGTexture::Linear);
                        node->replaceTexture(tex);
                        lastRenderedSeq_.store(curSeq, std::memory_order_release);
                        if (!active_) {
                            QMetaObject::invokeMethod(this, [this]() { setActiveState(true); }, Qt::QueuedConnection);
                        }
                    }
                }
            }
        }

        if (!node->hasTexture()) {
            if (!oldNode) delete node;
            return oldNode;
        }

        const double texAspect = (double)hdr->width / (double)hdr->height;
        const double itemAspect = width() / height();
        double uOff = 0.0, uSpan = 1.0;
        double vOff = 0.0, vSpan = 1.0;
        if (itemAspect > texAspect) {
            vSpan = texAspect / itemAspect;
            vOff = (1.0 - vSpan) * 0.5;
        } else if (itemAspect < texAspect) {
            uSpan = itemAspect / texAspect;
            uOff = (1.0 - uSpan) * 0.5;
        }
        // Vertically flip UVs (bottom-up OpenGL FBO pixels -> top-down QQuickItem) for 0ms CPU flip
        QRectF srcRect(uOff, 1.0 - vOff, uSpan, -vSpan);
        if (boundingRect() != lastRect_ || srcRect != lastSrcRect_) {
            QSGGeometry::updateTexturedRectGeometry(node->quadGeometry(), boundingRect(), srcRect);
            node->markDirty(QSGNode::DirtyGeometry);
            lastRect_ = boundingRect();
            lastSrcRect_ = srcRect;
        }
        return node;
    }

private:
    void setActiveState(bool v) {
        if (active_ != v) {
            active_ = v;
            emit activeChanged();
        }
    }

    void updateTimerInterval() {
        pollTimer_.setInterval(qMax(16, (int)qRound(1000.0 / qMax(1, fps_))));
        if (running_ && !shmName_.empty()) {
            if (!pollTimer_.isActive()) pollTimer_.start();
        } else {
            pollTimer_.stop();
        }
    }

    void unmapShm() {
        if (mapPtr_ != MAP_FAILED && mapPtr_ != nullptr) {
            ::munmap(mapPtr_, mapSize_);
        }
        mapPtr_ = nullptr;
        mapSize_ = 0;
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
        mappedIno_ = 0;
        mappedPid_ = 0;
        lastRenderedSeq_.store(0, std::memory_order_relaxed);
    }

    bool tryOpenOrRefresh() {
        if (shmDevPath_.empty()) return false;
        struct stat st{};
        if (::stat(shmDevPath_.c_str(), &st) != 0) {
            if (mapPtr_) {
                unmapShm();
                setActiveState(false);
            }
            return false;
        }
        if (mapPtr_) {
            auto* hdr = static_cast<we::WeShmHeader*>(mapPtr_);
            if (st.st_ino == mappedIno_ &&
                hdr->magic.load(std::memory_order_acquire) == we::kWeShmMagic &&
                hdr->ownerPid == mappedPid_) {
                return true;
            }
            unmapShm();
            setActiveState(false);
        }

        int fd = ::shm_open(shmName_.c_str(), O_RDWR, 0600);
        if (fd < 0) return false;
        struct stat fdSt{};
        if (::fstat(fd, &fdSt) != 0 || fdSt.st_size < (off_t)sizeof(we::WeShmHeader)) {
            ::close(fd);
            return false;
        }
        void* hdrMap = ::mmap(nullptr, sizeof(we::WeShmHeader), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (hdrMap == MAP_FAILED) {
            ::close(fd);
            return false;
        }
        auto* tmpHdr = static_cast<we::WeShmHeader*>(hdrMap);
        uint32_t magic = tmpHdr->magic.load(std::memory_order_acquire);
        uint32_t w = tmpHdr->width;
        uint32_t h = tmpHdr->height;
        uint32_t stride = tmpHdr->stride;
        uint32_t ownerPid = tmpHdr->ownerPid;
        uint64_t slotBytes = tmpHdr->slotBytes;
        ::munmap(hdrMap, sizeof(we::WeShmHeader));

        if (magic != we::kWeShmMagic || w == 0 || h == 0 || stride < w * 4u || slotBytes < (uint64_t)stride * h) {
            ::close(fd);
            return false;
        }
        uint64_t needBytes = sizeof(we::WeShmHeader) + slotBytes * we::kWeShmSlotCount;
        if ((uint64_t)fdSt.st_size < needBytes) {
            ::close(fd);
            return false;
        }

        void* fullMap = ::mmap(nullptr, (size_t)needBytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (fullMap == MAP_FAILED) {
            ::close(fd);
            return false;
        }
        fd_ = fd;
        mapPtr_ = fullMap;
        mapSize_ = (size_t)needBytes;
        mappedIno_ = fdSt.st_ino;
        mappedPid_ = ownerPid;
        lastRenderedSeq_.store(0, std::memory_order_relaxed);
        return true;
    }

    void onPoll() {
        if (!running_ || shmName_.empty()) return;
        ++pollTick_;
        bool needCheck = (mapPtr_ == nullptr) || ((pollTick_ % 30) == 0);
        if (!needCheck && mapPtr_) {
            auto* hdr = static_cast<we::WeShmHeader*>(mapPtr_);
            if (hdr->magic.load(std::memory_order_acquire) != we::kWeShmMagic || hdr->ownerPid != mappedPid_) {
                needCheck = true;
            }
        }
        if (needCheck && !tryOpenOrRefresh()) {
            return;
        }
        auto* hdr = static_cast<we::WeShmHeader*>(mapPtr_);
        if (!hdr) return;
        hdr->consumerHeartbeatMs.store(we::shmMonotonicMs(), std::memory_order_relaxed);
        uint64_t seq = hdr->writeSeq.load(std::memory_order_acquire);
        if (seq > 0 && seq != lastRenderedSeq_.load(std::memory_order_relaxed)) {
            update();
        }
    }

    QString shmDir_;
    std::string shmName_;
    std::string shmDevPath_;
    QTimer pollTimer_;
    int fps_ = 30;
    bool running_ = true;
    bool active_ = false;
    int fd_ = -1;
    void* mapPtr_ = nullptr;
    size_t mapSize_ = 0;
    ino_t mappedIno_ = 0;
    uint32_t mappedPid_ = 0;
    int pollTick_ = 0;
    std::atomic<uint64_t> lastRenderedSeq_{0};
    QRectF lastRect_;
    QRectF lastSrcRect_;
};

class WeSceneQmlPlugin final : public QQmlExtensionPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QQmlExtensionInterface_iid)

public:
    void registerTypes(const char* uri) override {
        qmlRegisterType<ShmFrameItem>(uri, 1, 0, "ShmFrameItem");
    }
};

} // namespace

#include "qml_plugin.moc"
