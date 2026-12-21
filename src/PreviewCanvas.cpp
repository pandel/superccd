#include "PreviewCanvas.h"

#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QThread>

#include <algorithm>
#include <cmath>

namespace {
constexpr int kMinimumWhiteBalancePickerSize = 16;
constexpr int kMaximumWhiteBalancePickerSize = 256;
constexpr int kWhiteBalancePickerSizeStep = 8;
constexpr int kSplitLineGrabDistance = 6;
// As for the other workers that render a scene.
constexpr uint kFrameThreadStackBytes = 16u * 1024u * 1024u;
const QColor kSurround(0x20, 0x20, 0x20);
}

PreviewCanvas::PreviewCanvas(QWidget *parent)
    : QLabel(parent)
{
    setAlignment(Qt::AlignCenter);
    setMinimumSize(480, 480);
    setAttribute(Qt::WA_OpaquePaintEvent);
}

PreviewCanvas::~PreviewCanvas()
{
    if (m_frameThread) {
        m_frameThread->wait();
    }
}

void PreviewCanvas::setScene(superccd::SceneImagePtr scene)
{
    m_scene = std::move(scene);
    // The placeholder gives way when the first view of the scene is developed.
    m_sceneAwaitsFrame = !m_placeholder.isNull() && m_scene;
    if (!m_sceneAwaitsFrame) {
        m_placeholder = QImage();
    }
    setMinimumSize(1, 1);
    setText(QString());
    m_whiteBalancePickerVisible = false;
    updateCanvasSize();
    update();
}

void PreviewCanvas::clearScene()
{
    m_scene.reset();
    m_placeholder = QImage();
    m_sceneAwaitsFrame = false;
    m_frame = QImage();
    m_frameState = FrameState();
    m_whiteBalancePickerVisible = false;
    setMinimumSize(480, 480);
    resize(480, 480);
    update();
}

void PreviewCanvas::setDisplayState(double zoom, const superccd::EditParams &params)
{
    m_zoom = std::max(zoom, 0.01);
    m_params = params;
    updateCanvasSize();
    update();
}

void PreviewCanvas::setWhiteBalancePickerEnabled(bool enabled)
{
    const QRect oldRect = whiteBalancePickerCanvasRect();
    m_whiteBalancePickerEnabled = enabled;
    if (!enabled) {
        m_whiteBalancePickerVisible = false;
    }
    updateWhiteBalancePickerArea(oldRect);
}

void PreviewCanvas::setWhiteBalancePickerPosition(const QPointF &position)
{
    const QRect oldRect = whiteBalancePickerCanvasRect();
    m_whiteBalancePickerPosition = position;
    m_whiteBalancePickerVisible =
        m_whiteBalancePickerEnabled && rect().contains(position.toPoint());
    updateWhiteBalancePickerArea(oldRect);
}

void PreviewCanvas::hideWhiteBalancePicker()
{
    const QRect oldRect = whiteBalancePickerCanvasRect();
    m_whiteBalancePickerVisible = false;
    updateWhiteBalancePickerArea(oldRect);
}

void PreviewCanvas::resizeWhiteBalancePicker(int wheelDelta)
{
    if (!m_whiteBalancePickerEnabled || wheelDelta == 0) {
        return;
    }

    const QRect oldRect = whiteBalancePickerCanvasRect();
    const int direction = wheelDelta > 0 ? 1 : -1;
    m_whiteBalancePickerSize = std::clamp(
        m_whiteBalancePickerSize + direction * kWhiteBalancePickerSizeStep,
        kMinimumWhiteBalancePickerSize,
        kMaximumWhiteBalancePickerSize);
    updateWhiteBalancePickerArea(oldRect);
}

QRect PreviewCanvas::whiteBalancePickerSourceRect() const
{
    if (!m_scene || !m_whiteBalancePickerEnabled
        || !m_whiteBalancePickerVisible || m_zoom <= 0.0) {
        return QRect();
    }

    const QRect canvasRect = whiteBalancePickerCanvasRect().intersected(rect());
    if (canvasRect.isEmpty()) {
        return QRect();
    }

    const int left = static_cast<int>(std::floor(canvasRect.left() / m_zoom));
    const int top = static_cast<int>(std::floor(canvasRect.top() / m_zoom));
    const int right = static_cast<int>(
        std::ceil((canvasRect.right() + 1.0) / m_zoom));
    const int bottom = static_cast<int>(
        std::ceil((canvasRect.bottom() + 1.0) / m_zoom));
    return QRect(QPoint(left, top), QPoint(right - 1, bottom - 1))
        .intersected(QRect(0, 0, m_scene->width, m_scene->height));
}

bool PreviewCanvas::FrameState::sameContent(const FrameState &other) const
{
    return scene == other.scene && params == other.params
        && splitCompare == other.splitCompare && referenceParams == other.referenceParams
        && referenceImage.cacheKey() == other.referenceImage.cacheKey()
        && referenceOnly == other.referenceOnly;
}

bool PreviewCanvas::FrameState::operator==(const FrameState &other) const
{
    return sameContent(other) && zoom == other.zoom && canvasSize == other.canvasSize
        && (!splitCompare || splitX == other.splitX);
}

PreviewCanvas::FrameState PreviewCanvas::currentFrameState() const
{
    FrameState state;
    state.scene = m_scene;
    state.params = m_params;
    state.zoom = m_zoom;
    state.canvasSize = size();
    state.splitCompare = m_splitCompare;
    state.splitX = m_splitCompare ? splitCanvasX() : 0;
    state.referenceParams = m_referenceParams;
    state.referenceImage = m_referenceImage;
    state.referenceOnly = m_referenceOnly;
    return state;
}

QImage PreviewCanvas::composeFrame(const FrameState &state, const QRect &canvasRect)
{
    QImage frame(canvasRect.size(), QImage::Format_RGB32);
    if (frame.isNull() || !state.scene) {
        return frame;
    }
    frame.fill(kSurround);
    QPainter painter(&frame);
    painter.translate(-canvasRect.topLeft());

    // Only the part asked for is developed, so slider feedback stays fast at
    // any zoom.
    const auto drawPart = [&state, &painter](const QRect &part,
                                             const superccd::EditParams &params) {
        if (part.isEmpty()) {
            return;
        }
        const QRectF sourceRect(
            static_cast<double>(part.x()) / state.zoom,
            static_cast<double>(part.y()) / state.zoom,
            static_cast<double>(part.width()) / state.zoom,
            static_cast<double>(part.height()) / state.zoom);
        painter.drawImage(part.topLeft(),
                          PreviewImageProcessing::renderRegion8(
                              *state.scene, params, sourceRect, part.size()));
    };

    // The reference picture has its own pixel size, so it is scaled to the
    // canvas instead of being developed.
    const auto drawReference = [&state, &painter](const QRect &part) {
        if (part.isEmpty()) {
            return;
        }
        const double scaleX =
            static_cast<double>(state.referenceImage.width()) / state.canvasSize.width();
        const double scaleY =
            static_cast<double>(state.referenceImage.height()) / state.canvasSize.height();
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(QRectF(part), state.referenceImage,
                          QRectF(part.x() * scaleX, part.y() * scaleY,
                                 part.width() * scaleX, part.height() * scaleY));
    };
    const bool hasReferenceImage = !state.referenceImage.isNull();
    const int width = state.canvasSize.width();
    const int height = state.canvasSize.height();

    if (hasReferenceImage && state.referenceOnly) {
        drawReference(canvasRect);
    } else if (state.splitCompare) {
        const QRect referencePart = canvasRect.intersected(QRect(0, 0, state.splitX, height));
        if (hasReferenceImage) {
            drawReference(referencePart);
        } else {
            drawPart(referencePart, state.referenceParams);
        }
        drawPart(canvasRect.intersected(QRect(state.splitX, 0, width - state.splitX, height)),
                 state.params);
    } else {
        drawPart(canvasRect, state.params);
    }
    return frame;
}

void PreviewCanvas::startFrame(const FrameState &state, const QRect &canvasRect)
{
    if (m_frameRunning || canvasRect.isEmpty()) {
        // The running frame is followed by a repaint, which asks again.
        return;
    }
    m_frameRunning = true;
    QThread *thread = QThread::create([this, state, canvasRect]() {
        const QImage frame = composeFrame(state, canvasRect);
        QMetaObject::invokeMethod(
            this, [this, state, canvasRect, frame]() { onFrameReady(state, canvasRect, frame); },
            Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->setStackSize(kFrameThreadStackBytes);
    m_frameThread = thread;
    thread->start();
}

void PreviewCanvas::onFrameReady(const FrameState &state, const QRect &canvasRect,
                                 const QImage &frame)
{
    m_frameRunning = false;
    if (!state.scene || !m_scene) {
        return;
    }
    m_frame = frame;
    m_frameRect = canvasRect;
    m_frameState = state;
    if (m_sceneAwaitsFrame && state.scene == m_scene) {
        m_sceneAwaitsFrame = false;
        m_placeholder = QImage();
    }
    // Paints the frame, and asks for the next one if the state has moved on.
    update();
}

void PreviewCanvas::paintEvent(QPaintEvent *event)
{
    if (!m_placeholder.isNull()) {
        if (m_sceneAwaitsFrame) {
            startFrame(currentFrameState(), visibleRegion().boundingRect());
        }
        QPainter painter(this);
        painter.fillRect(event->rect(), kSurround);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QSize size = m_placeholder.size().scaled(this->size(), Qt::KeepAspectRatio);
        const QRect target((width() - size.width()) / 2, (height() - size.height()) / 2,
                           size.width(), size.height());
        painter.drawImage(target, m_placeholder);
        if (!m_placeholderLabel.isEmpty()) {
            const QRect visible = visibleRegion().boundingRect();
            const QFontMetrics metrics = painter.fontMetrics();
            const QRect box(visible.left() + 8, visible.top() + 8,
                            metrics.horizontalAdvance(m_placeholderLabel) + 12,
                            metrics.height() + 6);
            painter.fillRect(box, QColor(0, 0, 0, 150));
            painter.setPen(Qt::white);
            painter.drawText(box, Qt::AlignCenter, m_placeholderLabel);
        }
        return;
    }
    if (!m_scene) {
        QLabel::paintEvent(event);
        return;
    }

    const QRect targetRect = event->rect().intersected(rect());
    if (targetRect.isEmpty()) {
        return;
    }

    const FrameState state = currentFrameState();
    const QRect visible = visibleRegion().boundingRect();
    const bool hasFrame = !m_frame.isNull();
    QPainter painter(this);
    if (hasFrame && state == m_frameState && m_frameRect.contains(targetRect)) {
        painter.drawImage(targetRect.topLeft(), m_frame,
                          targetRect.translated(-m_frameRect.topLeft()));
    } else if (!hasFrame || state.sameContent(m_frameState)) {
        // Nothing to show meanwhile, or only the view has moved: developed here.
        const QImage part = composeFrame(state, targetRect);
        painter.drawImage(targetRect.topLeft(), part);
        if (targetRect.contains(visible)) {
            m_frame = part;
            m_frameRect = targetRect;
            m_frameState = state;
        }
    } else {
        // Another scene or other develop settings: the frame at hand stays on
        // screen, stretched to its place, until the new one is developed.
        const double scaleX =
            static_cast<double>(width()) / std::max(m_frameState.canvasSize.width(), 1);
        const double scaleY =
            static_cast<double>(height()) / std::max(m_frameState.canvasSize.height(), 1);
        painter.fillRect(targetRect, kSurround);
        painter.setClipRect(targetRect);
        painter.drawImage(QRectF(m_frameRect.x() * scaleX, m_frameRect.y() * scaleY,
                                 m_frameRect.width() * scaleX, m_frameRect.height() * scaleY),
                          m_frame);
        painter.setClipping(false);
        startFrame(state, visible);
    }

    if (m_splitCompare && !(m_referenceOnly && !m_referenceImage.isNull())) {
        const int splitX = state.splitX;
        const bool hasReferenceImage = !m_referenceImage.isNull();
        painter.setPen(QPen(QColor(0, 0, 0, 160), 3));
        painter.drawLine(splitX, visible.top(), splitX, visible.bottom());
        painter.setPen(QPen(Qt::white, 1));
        painter.drawLine(splitX, visible.top(), splitX, visible.bottom());

        const auto drawTag = [&painter](const QString &text, const QPoint &corner,
                                        bool alignRight) {
            const QFontMetrics metrics = painter.fontMetrics();
            QRect box(0, 0, metrics.horizontalAdvance(text) + 12, metrics.height() + 6);
            box.moveTop(corner.y());
            if (alignRight) {
                box.moveRight(corner.x());
            } else {
                box.moveLeft(corner.x());
            }
            painter.fillRect(box, QColor(0, 0, 0, 150));
            painter.setPen(Qt::white);
            painter.drawText(box, Qt::AlignCenter, text);
        };
        drawTag(hasReferenceImage ? m_referenceLabel : tr("Original"),
                QPoint(splitX - 8, visible.top() + 8), true);
        drawTag(tr("Edited"), QPoint(splitX + 8, visible.top() + 8), false);
    }

    if (m_whiteBalancePickerEnabled && m_whiteBalancePickerVisible) {
        const QRect pickerRect = whiteBalancePickerCanvasRect();
        painter.setBrush(QColor(255, 255, 255, 20));
        painter.setPen(QPen(Qt::black, 3));
        painter.drawRect(pickerRect);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(Qt::white, 1, Qt::DashLine));
        painter.drawRect(pickerRect);
    }
}

void PreviewCanvas::setSplitCompare(bool enabled, const superccd::EditParams &reference)
{
    m_splitCompare = enabled;
    m_referenceParams = reference;
    update();
}

void PreviewCanvas::setPlaceholder(const QImage &image, const QString &label)
{
    m_placeholder = image;
    m_placeholderLabel = label;
    m_sceneAwaitsFrame = false;
    m_whiteBalancePickerVisible = false;
    setText(QString());
    update();
}

void PreviewCanvas::setReferenceImage(const QImage &image, const QString &label,
                                      bool referenceOnly)
{
    m_referenceImage = image;
    m_referenceLabel = label;
    m_referenceOnly = referenceOnly;
    update();
}

int PreviewCanvas::splitCanvasX() const
{
    const QRect visible = visibleRegion().boundingRect();
    if (visible.isEmpty()) {
        return width() / 2;
    }
    return visible.left()
        + static_cast<int>(std::lround(m_splitFraction * visible.width()));
}

bool PreviewCanvas::isNearSplitLine(const QPointF &canvasPosition) const
{
    return m_splitCompare && m_scene
        && std::abs(canvasPosition.x() - splitCanvasX()) <= kSplitLineGrabDistance;
}

void PreviewCanvas::setSplitFromCanvasX(double canvasX)
{
    const QRect visible = visibleRegion().boundingRect();
    if (visible.width() <= 0) {
        return;
    }
    const double fraction =
        std::clamp((canvasX - visible.left()) / visible.width(), 0.0, 1.0);
    if (fraction != m_splitFraction) {
        m_splitFraction = fraction;
        update();
    }
}

QRect PreviewCanvas::whiteBalancePickerCanvasRect() const
{
    if (!m_whiteBalancePickerEnabled || !m_whiteBalancePickerVisible) {
        return QRect();
    }

    const int left = static_cast<int>(
        std::lround(m_whiteBalancePickerPosition.x() - m_whiteBalancePickerSize * 0.5));
    const int top = static_cast<int>(
        std::lround(m_whiteBalancePickerPosition.y() - m_whiteBalancePickerSize * 0.5));
    return QRect(left, top, m_whiteBalancePickerSize, m_whiteBalancePickerSize);
}

void PreviewCanvas::updateWhiteBalancePickerArea(const QRect &oldRect)
{
    const QRect newRect = whiteBalancePickerCanvasRect();
    if (!oldRect.isEmpty()) {
        update(oldRect.adjusted(-3, -3, 3, 3));
    }
    if (!newRect.isEmpty()) {
        update(newRect.adjusted(-3, -3, 3, 3));
    }
}

void PreviewCanvas::updateCanvasSize()
{
    if (!m_scene) {
        return;
    }

    const QSize scaledSize(
        std::max(1, static_cast<int>(std::lround(m_scene->width * m_zoom))),
        std::max(1, static_cast<int>(std::lround(m_scene->height * m_zoom))));
    if (size() != scaledSize) {
        resize(scaledSize);
    }
}
