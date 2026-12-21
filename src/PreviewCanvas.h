#ifndef PREVIEWCANVAS_H
#define PREVIEWCANVAS_H

#include "PreviewImageProcessing.h"

#include <QImage>
#include <QLabel>
#include <QPointer>
#include <QPointF>
#include <QString>

class QThread;

class PreviewCanvas : public QLabel
{
public:
    explicit PreviewCanvas(QWidget *parent = nullptr);
    ~PreviewCanvas() override;

    void setScene(superccd::SceneImagePtr scene);
    void clearScene();
    void setDisplayState(double zoom, const superccd::EditParams &params);
    void setWhiteBalancePickerEnabled(bool enabled);
    void setWhiteBalancePickerPosition(const QPointF &position);
    void hideWhiteBalancePicker();
    void resizeWhiteBalancePicker(int wheelDelta);
    QRect whiteBalancePickerSourceRect() const;
    // Scene pixel under a canvas position.
    QPointF scenePosition(const QPointF &canvasPosition) const
    {
        return m_zoom > 0.0 ? canvasPosition / m_zoom : QPointF();
    }

    // Split comparison: the part of the view left of a draggable line is
    // rendered with the reference parameters, the part right of it with the
    // current ones. The line is placed relative to the visible part of the
    // canvas, so the owner has to repaint the canvas after scrolling.
    void setSplitCompare(bool enabled, const superccd::EditParams &reference);
    bool splitCompare() const { return m_splitCompare; }
    // Canvas x coordinate of the split line.
    int splitCanvasX() const;
    bool isNearSplitLine(const QPointF &canvasPosition) const;
    void setSplitFromCanvasX(double canvasX);

    // A picture that stands in for the reference side of the comparison, such
    // as the camera JPEG. It is stretched over the scene, whatever its pixel
    // size. With referenceOnly the whole canvas shows it (side-by-side view);
    // otherwise only the part left of the split line does. A null image
    // returns to the scene rendered with the reference parameters.
    void setReferenceImage(const QImage &image, const QString &label, bool referenceOnly);

    // A picture shown in place of the scene until the next scene is set, such
    // as the stored preview of an image that is still being developed. It is
    // fitted into the canvas, which keeps its size.
    void setPlaceholder(const QImage &image, const QString &label);
    // False once a scene is set, although the placeholder stays on screen
    // until the first view of that scene is developed.
    bool hasPlaceholder() const { return !m_placeholder.isNull() && !m_sceneAwaitsFrame; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QRect whiteBalancePickerCanvasRect() const;
    void updateWhiteBalancePickerArea(const QRect &oldRect);
    void updateCanvasSize();

    superccd::SceneImagePtr m_scene;
    superccd::EditParams m_params;
    double m_zoom = 1.0;
    bool m_whiteBalancePickerEnabled = false;
    bool m_whiteBalancePickerVisible = false;
    QPointF m_whiteBalancePickerPosition;
    int m_whiteBalancePickerSize = 64;
    bool m_splitCompare = false;
    superccd::EditParams m_referenceParams;
    double m_splitFraction = 0.5; // Position of the line within the visible width
    QImage m_referenceImage;
    QString m_referenceLabel;
    bool m_referenceOnly = false;
    QImage m_placeholder;
    QString m_placeholderLabel;

    // Everything the developed picture of the canvas depends on. The overlays
    // (split line, tags, white balance picker) are drawn on top and not part of it.
    struct FrameState {
        superccd::SceneImagePtr scene;
        superccd::EditParams params;
        double zoom = 1.0;
        QSize canvasSize;
        bool splitCompare = false;
        int splitX = 0;
        superccd::EditParams referenceParams;
        QImage referenceImage;
        bool referenceOnly = false;

        bool operator==(const FrameState &other) const;
        // The same picture, possibly at another zoom or split position.
        bool sameContent(const FrameState &other) const;
    };
    FrameState currentFrameState() const;
    // Develops a part of the canvas. Uses nothing of the widget, so it can run
    // on a worker thread.
    static QImage composeFrame(const FrameState &state, const QRect &canvasRect);
    void startFrame(const FrameState &state, const QRect &canvasRect);
    void onFrameReady(const FrameState &state, const QRect &canvasRect, const QImage &frame);

    // The developed view shown last. A change of the scene or of the develop
    // settings is developed on a worker thread while this one stays on screen;
    // scrolling and zooming are developed right away, as they expose small
    // parts or need the result at once.
    QImage m_frame;
    QRect m_frameRect;
    FrameState m_frameState;
    QPointer<QThread> m_frameThread;
    bool m_frameRunning = false;
    // A scene was set while the placeholder showed: it stays until the first
    // frame of the scene is there.
    bool m_sceneAwaitsFrame = false;
};

#endif
