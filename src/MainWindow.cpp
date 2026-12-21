#include "MainWindow.h"
#include "CatalogPanel.h"
#include "DngWriter.h"
#include "ExposureToolsWindow.h"
#include "FolderPanel.h"
#include "ImagePropertiesWindow.h"
#include "ManualWindow.h"
#include "PresetManager.h"
#include "ImageSettingsManager.h"
#include "PreviewCanvas.h"
#include "PreviewImageProcessing.h"
#include "RawTherapeeLink.h"
#include "ThumbnailTileDelegate.h"
#include "TransitionCurveWidget.h"

#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAction>
#include <QActionGroup>
#include <QGuiApplication>
#include <QMenu>
#include <QMenuBar>
#include <QScopeGuard>
#include <QScreen>
#include <QBoxLayout>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QImageReader>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMimeData>
#include <QMouseEvent>
#include <QPixmap>
#include <QProgressBar>
#include <QProgressDialog>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QStackedWidget>
#include <QStyle>
#include <QStyleOptionGroupBox>
#include <QStringList>
#include <QTimer>
#include <QTransform>
#include <QWheelEvent>
#include <QWidget>
#include <QCoreApplication>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <algorithm>
#include <QMessageBox>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <cmath>
#include <cstdint>

namespace {
constexpr int kDefaultDelaySliderValue = 20;
constexpr int kDefaultSmoothnessSliderValue = 50;
// Default slider position for Merge start. The slider is non-linear: 0..80 maps
// linearly to start = 0..0.9985 and 80..100 is a smoothstep up to 1.0. Position
// 72 is start ~= 0.90: S stays linear until it clips and has about 8x less noise
// than R, so R only takes over just below clipping.
constexpr int kDefaultStartSliderValue = 72;
constexpr double kDefaultMergeStart = 0.90;
constexpr double kDefaultMergeWidth = 0.20;
constexpr int kDefaultPreviewZoomSliderValue = 35;
constexpr bool kDefaultAutoPreview = true;
constexpr int kPreviewExportSixMpShortSide = 2016;
constexpr int kMinimumKelvin = 2000;
constexpr int kMaximumKelvin = 20000;
constexpr int kTemperatureSliderSteps = 1000;

// The Temperature slider is uniform in mired, because equal Kelvin steps are huge
// color changes at low temperatures and invisible ones at high temperatures.
int kelvinFromSlider(int position)
{
    const double low = 1.0e6 / kMaximumKelvin;
    const double high = 1.0e6 / kMinimumKelvin;
    const double t = static_cast<double>(position) / kTemperatureSliderSteps;
    const double kelvin = 1.0e6 / (high + (low - high) * t);
    return static_cast<int>(std::lround(kelvin / 10.0) * 10);
}

int sliderFromKelvin(int kelvin)
{
    const double low = 1.0e6 / kMaximumKelvin;
    const double high = 1.0e6 / kMinimumKelvin;
    const double mired = 1.0e6 / std::clamp(kelvin, kMinimumKelvin, kMaximumKelvin);
    return static_cast<int>(std::lround((high - mired) / (high - low) * kTemperatureSliderSteps));
}
constexpr int kItemPreviewRotationRole = Qt::UserRole + 1;
constexpr int kItemIsF200RawRole = Qt::UserRole + 2;
// The thumbnail for the tile view (a QPixmap), and whether the image has
// develop settings of its own.
constexpr int kItemThumbnailRole = Qt::UserRole + 3;
constexpr int kItemDevelopSettingsRole = Qt::UserRole + 4;
// An image that is no longer in its folder, shown from the library, and the
// key of its library entry.
constexpr int kItemMissingRole = Qt::UserRole + 5;
constexpr int kItemLibraryKeyRole = Qt::UserRole + 6;
// Rating (0..5) and color label of the catalog record of the image.
constexpr int kItemRatingRole = Qt::UserRole + 7;
constexpr int kItemLabelRole = Qt::UserRole + 8;
// A file of the folder that is not a raw file: shown in the grid, locked.
constexpr int kItemLockedRole = Qt::UserRole + 9;
// Catalog view: the library was asked for the picture of this tile.
constexpr int kItemTileTriedRole = Qt::UserRole + 10;
// Long side of a picture shown from a locked file in the preview area.
constexpr int kLockedPreviewSize = 2048;
// Long side of the stored tile thumbnails, enough for the largest tiles.
constexpr int kTileThumbnailSize = 512;
// The catalog view: tiles this far outside the visible ones get their picture,
// and tiles further away than the second number lose it again.
constexpr int kTileLoadMargin = 40;
constexpr int kTileKeepMargin = 120;
constexpr int kTileLoadBatch = 24;

// Files the app opens: S3 Pro / S5 Pro RAF, and F200EXR RAW dumps.
bool isSupportedInputFile(const QString &file)
{
    return file.endsWith(QLatin1String(".raf"), Qt::CaseInsensitive) ||
        SuperCCDProcessor::isF200ExrRaw(file);
}

// Keeps the mouse wheel from changing a control, so the wheel scrolls the
// settings column even while the pointer is over a slider.
class WheelIgnoreFilter : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Wheel) {
            // Ignored events travel on to the parent, here the scroll area.
            event->ignore();
            return true;
        }
        return QObject::eventFilter(watched, event);
    }
};

// Results the list loader may have waiting before it pauses, so that it does
// not read far ahead of what the window has taken up.
constexpr int kListLoaderBacklog = 24;
constexpr int kFolderRescanDelayMs = 1000;
constexpr int kMaximumRecentLibraries = 5;
// Most images a search lists; each takes a thumbnail in memory.
constexpr int kMaximumSearchResults = 400;
constexpr int kCatalogFlushDelayMs = 1500;
// Share of the current zoom that one wheel notch adds or takes away.
constexpr double kWheelZoomSharePerNotch = 0.06;
constexpr uint kRenderThreadStackBytes = 16u * 1024u * 1024u;
const char kPreviewCanvasStyle[] = "background:#202020; color:#d0d0d0; border:1px solid #505050;";

enum class PreviewExportSize {
    FullSize = 0,
    SixMp = 1
};

enum class PreviewExportFormat {
    Jpeg = 0,
    Tiff16 = 1
};

// --- Merge start slider mapping -------------------------------------------
// The Merge start slider (0..100) is a non-linear control over the actual
// S-brightness start (0..1): the first 80% of the slider is linear
// (0..0.9985) and the last 20% is a smoothstep that lets the user reach
// pure S (start = 1.0) with fine control. The fine zone is intentionally
// narrow because the useful adjustments live in the very top fraction of
// the S brightness range -- in practice the difference between start =
// 0.99 and start = 1.0 is far too coarse to be useful on a 100-step
// slider, so the linear zone is pushed almost all the way to 1.0 and the
// fine zone covers only the last 0.15%.
namespace {
constexpr double kMergeStartSliderLinearCeiling = 80.0;
constexpr double kMergeStartLinearMax = 0.9985;

double mergeStartFromSlider(int sliderValue)
{
    const double s = std::clamp(static_cast<double>(sliderValue), 0.0, 100.0);
    if (s <= kMergeStartSliderLinearCeiling) {
        return s * (kMergeStartLinearMax / kMergeStartSliderLinearCeiling);
    }
    const double u = (s - kMergeStartSliderLinearCeiling)
                     / (100.0 - kMergeStartSliderLinearCeiling);
    return kMergeStartLinearMax + (1.0 - kMergeStartLinearMax) * (u * u * (3.0 - 2.0 * u));
}

int sliderFromMergeStart(double start)
{
    const double st = std::clamp(start, 0.0, 1.0);
    if (st <= kMergeStartLinearMax) {
        return static_cast<int>(std::lround(
            st * (kMergeStartSliderLinearCeiling / kMergeStartLinearMax)));
    }
    // Invert the smoothstep on the last 20%: solve 3u^2 - 2u^3 = s
    // (where s = (start - 0.99) / 0.01) using Newton's method.
    const double s = (st - kMergeStartLinearMax) / (1.0 - kMergeStartLinearMax);
    double u = 0.5;
    for (int i = 0; i < 50; ++i) {
        const double f = 3.0 * u * u - 2.0 * u * u * u - s;
        const double fp = 6.0 * u - 6.0 * u * u;
        if (std::abs(fp) < 1e-12) {
            break;
        }
        const double next = u - f / fp;
        u = std::clamp(next, 0.0, 1.0);
        if (std::abs(next - u) < 1e-9) {
            break;
        }
    }
    const double slider = kMergeStartSliderLinearCeiling
                          + (100.0 - kMergeStartSliderLinearCeiling) * u;
    return static_cast<int>(std::lround(std::clamp(slider, 0.0, 100.0)));
}
} // namespace

// The conversion settings stored in a preset or in the sidecar of an image.
ConversionSettings conversionSettingsFromJson(const QJsonObject &presetData)
{
    ConversionSettings settings;
    settings.exportMode = ExportMode::RawCfa6MP;
    settings.rTransitionStart = presetData.value(QStringLiteral("rTransitionStart")).toDouble(kDefaultMergeStart);
    settings.rTransitionDelay = presetData.value(QStringLiteral("rTransitionDelay")).toDouble(kDefaultMergeWidth);
    settings.rTransitionSmoothness = presetData.value(QStringLiteral("rTransitionSmoothness")).toDouble(0.5);
    settings.rLumaNoiseReduction = presetData.value(QStringLiteral("rLumaNoiseReduction")).toDouble(0.0);
    settings.chromaNoiseReduction = presetData.value(QStringLiteral("chromaNoiseReduction")).toDouble(0.5);
    settings.lumaNoiseReduction = presetData.value(QStringLiteral("lumaNoiseReduction")).toDouble(0.5);
    settings.removeDefects = presetData.value(QStringLiteral("removeDefects")).toBool(true);
    settings.correctPreviewOutliers = presetData.value(QStringLiteral("correctPreviewOutliers")).toBool(false);
    return settings;
}

// The values the controls hold after MainWindow::applyParameterSettings and
// MainWindow::currentSettings returns: the sliders step in whole percent. Keep
// in step with those two.
ConversionSettings asHeldByControls(ConversionSettings settings)
{
    const auto percent = [](double value, int minimum) {
        return static_cast<double>(
                   std::clamp(static_cast<int>(value * 100.0 + 0.5), minimum, 100)) / 100.0;
    };
    settings.rTransitionStart = mergeStartFromSlider(sliderFromMergeStart(settings.rTransitionStart));
    settings.rTransitionDelay = percent(settings.rTransitionDelay, 1);
    settings.rTransitionSmoothness = percent(settings.rTransitionSmoothness, 0);
    settings.rLumaNoiseReduction = percent(settings.rLumaNoiseReduction, 0);
    settings.chromaNoiseReduction = percent(settings.chromaNoiseReduction, 0);
    settings.lumaNoiseReduction = percent(settings.lumaNoiseReduction, 0);
    return settings;
}

QSettings appSettings()
{
    return QSettings(QStringLiteral("superccd"), QStringLiteral("superccd2dng"));
}

bool isMissingItem(const QListWidgetItem *item)
{
    return item && item->data(kItemMissingRole).toBool();
}

bool isLockedItem(const QListWidgetItem *item)
{
    return item && item->data(kItemLockedRole).toBool();
}

// An entry that is only shown: nothing is developed, converted or exported.
bool isPassiveItem(const QListWidgetItem *item)
{
    return isMissingItem(item) || isLockedItem(item);
}

QString listItemPath(const QListWidgetItem *item)
{
    if (!item) {
        return QString();
    }
    const QString storedPath = item->data(Qt::UserRole).toString();
    return storedPath.isEmpty() ? item->text() : storedPath;
}

int previewRotationFromMetadata(const SuperCCDMetadata &metadata)
{
    const int flip = metadata.flip < 0 ? -metadata.flip : metadata.flip;
    switch (flip) {
    case 3:
        return 180;
    case 5:
        return 270;
    case 6:
        return 90;
    case 2:
        return 180;
    case 1:
        return 270;
    default:
        return 0;
    }
}

// The camera stores its preview landscape and records the rotation separately,
// so the list turns the thumbnail the same way as the photo.
QImage rotatedThumbnail(const QImage &thumbnail, int rotation)
{
    if (thumbnail.isNull() || rotation % 360 == 0) {
        return thumbnail;
    }
    return thumbnail.transformed(QTransform().rotate(rotation));
}

// What the list shows for a file, read from the raw file itself: the preview
// the camera stored in it and the shooting data. Safe to call from any thread.
PreviewLibrary::Entry readListEntryFromRaw(const QString &file, QString *problems)
{
    PreviewLibrary::Entry entry;
    QImage thumbnail;
    QString thumbnailError;
    QString metadataError;
    SuperCCDProcessor::extractEmbeddedThumbnail(file, thumbnail, &thumbnailError);
    SuperCCDProcessor::readListMetadata(file, entry.metadata, &metadataError);
    entry.rotation = previewRotationFromMetadata(entry.metadata);
    entry.preview = PreviewLibrary::reduced(rotatedThumbnail(thumbnail, entry.rotation));
    entry.isF200Dump = SuperCCDProcessor::isF200ExrDump(file);
    if (problems) {
        if (!thumbnailError.isEmpty()) {
            *problems += QStringLiteral("\nThumbnail error: %1").arg(thumbnailError);
        }
        if (!metadataError.isEmpty()) {
            *problems += QStringLiteral("\nMetadata error: %1").arg(metadataError);
        }
    }
    return entry;
}

QString displayCameraModel(const SuperCCDMetadata &metadata)
{
    const QString make = metadata.make.trimmed();
    const QString model = metadata.model.trimmed();
    if (model.isEmpty()) {
        return make;
    }
    if (!make.isEmpty() && !model.startsWith(make, Qt::CaseInsensitive)) {
        return make + QLatin1Char(' ') + model;
    }
    return model;
}

QString formatShutterSpeed(double shutterSeconds)
{
    if (!(shutterSeconds > 0.0)) {
        return QString();
    }
    if (shutterSeconds >= 1.0) {
        if (std::fabs(shutterSeconds - std::round(shutterSeconds)) < 0.01) {
            return QStringLiteral("%1 s").arg(static_cast<int>(std::round(shutterSeconds)));
        }
        return QStringLiteral("%1 s").arg(QString::number(shutterSeconds, 'f', shutterSeconds >= 10.0 ? 1 : 2));
    }

    const double denominator = 1.0 / shutterSeconds;
    return QStringLiteral("1/%1 s").arg(QString::number(std::round(denominator)));
}

// EXR DR photos list their DR setting and ISO together, since the two decide
// how far the shot was underexposed to hold the highlights.
bool showsDynamicRangeDetail(const SuperCCDMetadata &metadata)
{
    return metadata.exrDynamicRangeMode && metadata.dynamicRangePercent > 0;
}

QString formatCameraSummary(const SuperCCDMetadata &metadata)
{
    QStringList parts;
    const QString model = displayCameraModel(metadata);
    if (!model.isEmpty()) {
        parts.append(model);
    }
    if (!metadata.filmMode.isEmpty()) {
        parts.append(metadata.filmMode);
    }
    return parts.join(QStringLiteral("  "));
}

QString formatExposureSummary(const SuperCCDMetadata &metadata)
{
    QStringList parts;
    if (metadata.iso > 0 && !showsDynamicRangeDetail(metadata)) {
        parts.append(QStringLiteral("ISO %1").arg(metadata.iso));
    }
    const QString shutter = formatShutterSpeed(metadata.shutter);
    if (!shutter.isEmpty()) {
        parts.append(shutter);
    }
    if (metadata.aperture > 0.0) {
        parts.append(QStringLiteral("f/%1").arg(QString::number(metadata.aperture, 'f', 1)));
    }
    return parts.join(QStringLiteral("  "));
}

QString formatLensSummary(const SuperCCDMetadata &metadata)
{
    QStringList parts;
    if (metadata.focalLength > 0.0) {
        const int precision = std::fabs(metadata.focalLength - std::round(metadata.focalLength)) < 0.05 ? 0 : 1;
        parts.append(QStringLiteral("%1 mm").arg(QString::number(metadata.focalLength, 'f', precision)));
    }
    if (!metadata.shootingMode.isEmpty()) {
        parts.append(metadata.shootingMode);
    }
    // Outside EXR DR the setting is still shown when it is not the default.
    if (showsDynamicRangeDetail(metadata) || metadata.dynamicRangePercent > 100) {
        parts.append(QStringLiteral("DR%1%2")
                         .arg(metadata.dynamicRangePercent)
                         .arg(metadata.dynamicRangeAuto ? QStringLiteral(" (auto)") : QString()));
    }
    if (showsDynamicRangeDetail(metadata) && metadata.iso > 0) {
        parts.append(QStringLiteral("ISO %1").arg(metadata.iso));
    }
    if (!metadata.lensModel.trimmed().isEmpty()) {
        parts.append(metadata.lensModel.trimmed());
    }
    return parts.join(QStringLiteral("  "));
}

int collapsedGroupBoxHeight(const QGroupBox *groupBox)
{
    if (!groupBox) {
        return 0;
    }

    QStyleOptionGroupBox option;
    option.initFrom(groupBox);
    option.text = groupBox->title();
    option.lineWidth = groupBox->style()->pixelMetric(QStyle::PM_DefaultFrameWidth, &option, groupBox);
    option.subControls = QStyle::SC_GroupBoxFrame | QStyle::SC_GroupBoxLabel | QStyle::SC_GroupBoxCheckBox;

    const QSize collapsedSize =
        groupBox->style()->sizeFromContents(QStyle::CT_GroupBox, &option, QSize(0, 0), groupBox);
    return std::max(collapsedSize.height(), groupBox->fontMetrics().height() + 14);
}

QWidget *createFileListRow(const QString &displayName,
                           const QString &fullPath,
                           const QImage &thumbnail,
                           const SuperCCDMetadata &metadata,
                           QWidget *parent)
{
    QWidget *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(8);

    QLabel *thumbLabel = new QLabel(row);
    thumbLabel->setObjectName(QStringLiteral("thumbLabel"));
    thumbLabel->setFixedSize(96, 64);
    thumbLabel->setAlignment(Qt::AlignCenter);
    thumbLabel->setStyleSheet(QStringLiteral("background:#2a2a2a; border:1px solid #505050;"));
    if (!thumbnail.isNull()) {
        thumbLabel->setPixmap(QPixmap::fromImage(thumbnail.scaled(96, 64,
                                                                  Qt::KeepAspectRatio,
                                                                  Qt::SmoothTransformation)));
    } else {
        thumbLabel->setText(QStringLiteral("No\nthumb"));
    }
    // Mark for images with develop settings of their own, shown by
    // MainWindow::updateDevelopBadge().
    constexpr int kBadgeSize = 18;
    QLabel *badge = new QLabel(QString(QChar(0x2699)), thumbLabel);
    badge->setObjectName(QStringLiteral("developBadge"));
    badge->setAlignment(Qt::AlignCenter);
    badge->setFixedSize(kBadgeSize, kBadgeSize);
    badge->move(thumbLabel->width() - kBadgeSize - 2, 2);
    badge->setStyleSheet(QStringLiteral(
        "background: rgba(0,0,0,190); border: 1px solid #ffd060; border-radius: 9px;"
        " color: #ffd060; font-size: 12px;"));
    badge->hide();

    QWidget *textContainer = new QWidget(row);
    auto *textLayout = new QVBoxLayout(textContainer);
    textLayout->setContentsMargins(0, 0, 0, 0);
    textLayout->setSpacing(0);

    QLabel *nameLabel = new QLabel(displayName, textContainer);
    QFont nameFont = nameLabel->font();
    nameFont.setBold(true);
    nameLabel->setFont(nameFont);
    nameLabel->setToolTip(fullPath);
    nameLabel->setWordWrap(true);
    nameLabel->setTextInteractionFlags(Qt::NoTextInteraction);
    textLayout->addWidget(nameLabel);

    const auto addMetaLabel = [textContainer, textLayout, &fullPath](const QString &text) {
        if (text.isEmpty()) {
            return;
        }
        QLabel *label = new QLabel(text, textContainer);
        label->setToolTip(fullPath);
        label->setWordWrap(true);
        label->setTextInteractionFlags(Qt::NoTextInteraction);
        QFont metaFont = label->font();
        metaFont.setPointSizeF(std::max(8.0, metaFont.pointSizeF() - 1.0));
        label->setFont(metaFont);
        label->setStyleSheet(QStringLiteral("color:#707070;"));
        textLayout->addWidget(label);
    };

    addMetaLabel(formatCameraSummary(metadata));
    addMetaLabel(formatExposureSummary(metadata));
    addMetaLabel(formatLensSummary(metadata));

    layout->addWidget(thumbLabel, 0);
    layout->addWidget(textContainer, 1);
    return row;
}

QImage resizeForPreviewExport(const QImage &image, PreviewExportSize exportSize)
{
    if (image.isNull() || exportSize == PreviewExportSize::FullSize) {
        return image;
    }

    const int targetShortSide = kPreviewExportSixMpShortSide;
    const int shortSide = std::min(image.width(), image.height());
    if (shortSide <= targetShortSide) {
        return image;
    }

    const double scale = static_cast<double>(targetShortSide) / static_cast<double>(shortSide);
    const QSize targetSize(std::max(1, static_cast<int>(std::round(image.width() * scale))),
                           std::max(1, static_cast<int>(std::round(image.height() * scale))));

    QImage scaled = image;
    while (scaled.width() / 2 >= targetSize.width() && scaled.height() / 2 >= targetSize.height()) {
        scaled = scaled.scaled(QSize(std::max(targetSize.width(), scaled.width() / 2),
                                     std::max(targetSize.height(), scaled.height() / 2)),
                               Qt::IgnoreAspectRatio,
                               Qt::SmoothTransformation);
    }

    if (scaled.size() != targetSize) {
        scaled = scaled.scaled(targetSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }

    return scaled;
}
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_fileList(new QListWidget(this))
    , m_outputFolder(new QLineEdit(this))
    , m_rTransitionStartSlider(new QSlider(Qt::Horizontal, this))
    , m_rTransitionDelaySlider(new QSlider(Qt::Horizontal, this))
    , m_rTransitionSmoothnessSlider(new QSlider(Qt::Horizontal, this))
    , m_rLumaNoiseReductionSlider(new QSlider(Qt::Horizontal, this))
    , m_chromaNoiseReductionSlider(new QSlider(Qt::Horizontal, this))
    , m_previewZoomSlider(new QSlider(Qt::Horizontal, this))
    , m_whiteBalancePickerButton(new QPushButton(tr("White Balance Picker: Off"), this))
    , m_previewRotationCombo(new QComboBox(this))
    , m_previewMethodRow(new QWidget(this))
    , m_previewMethodReconstructionButton(new QRadioButton(tr("Reconstruction"), this))
    , m_previewMethodAmazeButton(new QRadioButton(tr("Amaze debayer"), this))
    , m_previewMethodGroup(new QButtonGroup(this))
    , m_correctPreviewOutliersCheckBox(
          new QCheckBox(tr("Correct isolated light/dark pixels"), this))
    , m_autoPreviewCheckBox(new QCheckBox(tr("Update preview automatically"), this))
    , m_showExposureToolsCheckBox(new QCheckBox(tr("Exposure tools window"), this))
    , m_exposureToolsWindow(new ExposureToolsWindow(this))
    , m_previewWindow(new QWidget(this, Qt::Window))
    , m_previewScrollArea(new QScrollArea(m_previewWindow))
    , m_previewLabel(new PreviewCanvas(m_previewScrollArea))
    , m_showPreviewButton(new QPushButton(tr("Show Preview"), this))
    , m_previewButton(new QPushButton(tr("Update Preview"), this))
    , m_exportPreviewButton(new QPushButton(tr("Export Preview"), this))
    , m_convertCurrentButton(new QPushButton(tr("Convert"), this))
    , m_convertAllButton(new QPushButton(tr("Convert All"), this))
    , m_exportRafButton(new QPushButton(tr("Export RAF"), this))
    , m_exportAllRafButton(new QPushButton(tr("Export All RAF"), this))
    , m_exportPlaneImagesCheckBox(new QCheckBox(tr("Export S/R Planes"), this))
    , m_openInRawTherapeeCheckBox(new QCheckBox(tr("Open in RawTherapee"), this))
    , m_presetCombo(new QComboBox(this))
    , m_savePresetButton(new QPushButton(tr("Save current"), this))
    , m_resetPresetButton(new QPushButton(tr("Reset"), this))
    , m_presetManager(new PresetManager())
    , m_imageSettingsManager(new ImageSettingsManager())
    , m_statusLabel(new QLabel(tr("Ready."), this))
    , m_statusClearTimer(new QTimer(this))
    , m_autoPreviewTimer(new QTimer(this))
    , m_exposureScopeTimer(new QTimer(this))
    , m_rTransitionStartSpinBox(new QSpinBox(this))
    , m_rTransitionDelaySpinBox(new QSpinBox(this))
    , m_rTransitionSmoothnessSpinBox(new QSpinBox(this))
    , m_rLumaNoiseReductionSpinBox(new QSpinBox(this))
    , m_chromaNoiseReductionSpinBox(new QSpinBox(this))
    , m_transitionCurveWidget(new TransitionCurveWidget(this))
    , m_previewZoomSpinBox(new QSpinBox(this))
{
    setWindowTitle(tr("SuperCCD RAF to DNG Converter v%1").arg(QString::fromLatin1(APP_VERSION_STRING)));
    resize(900, 760);
    setAcceptDrops(true);

    QWidget *central = new QWidget(this);
    setCentralWidget(central);

    m_previewWindow->setWindowTitle(tr("Preview"));
    m_previewWindow->setMinimumSize(520, 360);
    m_previewWindow->resize(1000, 760);
    QVBoxLayout *previewWindowLayout = new QVBoxLayout(m_previewWindow);
    previewWindowLayout->setContentsMargins(0, 0, 0, 0);

    // Preview panel: the edited view and, for the side-by-side comparison, a
    // second view of the same scene with neutral develop settings. The panel
    // sits in the main window or in the preview window, depending on the layout.
    m_previewPanel = new QWidget(this);
    m_compareCombo = new QComboBox(m_previewPanel);
    m_compareCombo->addItem(tr("Off"), static_cast<int>(CompareMode::Off));
    m_compareCombo->addItem(tr("Side by side"), static_cast<int>(CompareMode::SideBySide));
    m_compareCombo->addItem(tr("Split line"), static_cast<int>(CompareMode::Split));
    m_compareCombo->addItem(tr("Camera JPEG, side by side"),
                            static_cast<int>(CompareMode::JpegSideBySide));
    m_compareCombo->addItem(tr("Camera JPEG, split line"),
                            static_cast<int>(CompareMode::JpegSplit));
    m_compareCombo->setToolTip(
        tr("Compares the edited image with the same image at neutral develop settings, "
           "or with the camera JPEG of the same name next to the raw file. Side by side "
           "shows both images with linked zoom and scrolling. Split line shows the "
           "reference left of a line that can be dragged with the mouse."));
    m_originalScrollArea = new QScrollArea(m_previewPanel);
    m_originalCanvas = new PreviewCanvas(m_originalScrollArea);
    m_originalCanvas->setStyleSheet(QString::fromLatin1(kPreviewCanvasStyle));
    m_originalScrollArea->setWidget(m_originalCanvas);
    m_originalScrollArea->setWidgetResizable(false);
    // The image sits in the middle of a dark surround, like the canvas itself.
    for (QScrollArea *area : {m_previewScrollArea, m_originalScrollArea}) {
        area->setAlignment(Qt::AlignCenter);
        QPalette surround = area->viewport()->palette();
        surround.setColor(QPalette::Window, QColor(0x20, 0x20, 0x20));
        area->viewport()->setPalette(surround);
        area->viewport()->setBackgroundRole(QPalette::Window);
        area->viewport()->setAutoFillBackground(true);
    }
    for (PreviewCanvas *canvas : {m_previewLabel, m_originalCanvas}) {
        canvas->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(canvas, &QWidget::customContextMenuRequested, this,
                [this, canvas](const QPoint &position) {
                    if (hasCurrentPreview()) {
                        showImageContextMenu(m_lastPreviewedInputPath,
                                             canvas->mapToGlobal(position));
                    }
                });
    }
    m_fileList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_fileList, &QWidget::customContextMenuRequested, this,
            [this](const QPoint &position) {
                if (const QListWidgetItem *item = m_fileList->itemAt(position)) {
                    showImageContextMenu(listItemPath(item),
                                         m_fileList->viewport()->mapToGlobal(position));
                }
            });
    m_originalScrollArea->viewport()->installEventFilter(this);
    m_originalCanvas->installEventFilter(this);
    {
        // Switch between the preview and the tile view, followed by the
        // controls of the view that is shown.
        m_previewViewButton = new QPushButton(tr("Preview"), m_previewPanel);
        m_gridViewButton = new QPushButton(tr("Grid"), m_previewPanel);
        m_previewViewButton->setCheckable(true);
        m_gridViewButton->setCheckable(true);
        m_previewViewButton->setToolTip(tr("The preview of the selected image."));
        m_gridViewButton->setToolTip(
            tr("The images of the list as tiles. Double-click a tile to open its preview."));
        connect(m_previewViewButton, &QPushButton::clicked, this,
                [this]() { setCenterView(CenterView::Preview); });
        connect(m_gridViewButton, &QPushButton::clicked, this,
                [this]() { setCenterView(CenterView::Grid); });

        m_compareControls = new QWidget(m_previewPanel);
        QHBoxLayout *compareLayout = new QHBoxLayout(m_compareControls);
        compareLayout->setContentsMargins(0, 0, 0, 0);
        compareLayout->addWidget(new QLabel(tr("Compare:"), m_compareControls));
        compareLayout->addWidget(m_compareCombo);

        m_tileSizeCombo = new QComboBox(m_previewPanel);
        m_tileSizeCombo->addItem(tr("Small"), 120);
        m_tileSizeCombo->addItem(tr("Medium"), 180);
        m_tileSizeCombo->addItem(tr("Large"), 260);
        m_tileSizeCombo->addItem(tr("Extra large"), 360);
        m_tileSizeCombo->setToolTip(tr("Size of the tiles: smaller tiles show more images at once."));
        m_gridControls = new QWidget(m_previewPanel);
        QHBoxLayout *gridLayout = new QHBoxLayout(m_gridControls);
        gridLayout->setContentsMargins(0, 0, 0, 0);
        gridLayout->addWidget(new QLabel(tr("Tile size:"), m_gridControls));
        gridLayout->addWidget(m_tileSizeCombo);
        m_otherFilesCheckBox = new QCheckBox(tr("Other files"), m_gridControls);
        m_otherFilesCheckBox->setToolTip(
            tr("Also shows the files of the folder that are not raw files, such as JPEGs, "
               "marked with a lock. They can be looked at, but are not worked on and do not "
               "enter the catalog."));
        m_otherFilesCheckBox->setChecked(
            appSettings().value(QStringLiteral("ui/showOtherFiles"), false).toBool());
        gridLayout->addSpacing(12);
        gridLayout->addWidget(m_otherFilesCheckBox);
        connect(m_otherFilesCheckBox, &QCheckBox::toggled, this, [this](bool shown) {
            appSettings().setValue(QStringLiteral("ui/showOtherFiles"), shown);
            refreshOtherFiles();
        });
        connect(m_tileSizeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this](int index) { setGridTileSize(m_tileSizeCombo->itemData(index).toInt()); });

        // Zoom of the preview: a second handle on the zoom of the settings.
        m_zoomControls = new QWidget(m_previewPanel);
        m_barZoomSlider = new QSlider(Qt::Horizontal, m_zoomControls);
        m_barZoomSlider->setRange(m_previewZoomSlider->minimum(), m_previewZoomSlider->maximum());
        m_barZoomSlider->setValue(m_previewZoomSlider->value());
        m_barZoomSlider->setToolTip(tr("Zoom of the preview."));
        m_barZoomLabel = new QLabel(m_zoomControls);
        m_barZoomLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_barZoomLabel->setMinimumWidth(m_barZoomLabel->fontMetrics().horizontalAdvance(
            QStringLiteral("400%")));
        m_barZoomLabel->setText(QStringLiteral("%1%").arg(m_previewZoomSlider->value()));
        QPushButton *fitButton = new QPushButton(tr("Fit"), m_zoomControls);
        fitButton->setToolTip(tr("Shows the whole image."));
        QHBoxLayout *zoomLayout = new QHBoxLayout(m_zoomControls);
        zoomLayout->setContentsMargins(0, 0, 0, 0);
        zoomLayout->addWidget(new QLabel(tr("Zoom:"), m_zoomControls));
        zoomLayout->addWidget(m_barZoomSlider, 1);
        zoomLayout->addWidget(m_barZoomLabel);
        zoomLayout->addWidget(fitButton);
        // The slider covers 5% to 400%, so a single step of it is hard to hit.
        QPushButton *actualSizeButton = new QPushButton(tr("100%"), m_zoomControls);
        actualSizeButton->setToolTip(
            tr("Shows the image at its actual size, one image pixel per screen pixel."));
        zoomLayout->addWidget(actualSizeButton);
        connect(actualSizeButton, &QPushButton::clicked, this,
                [this]() { m_previewZoomSlider->setValue(100); });
        connect(m_barZoomSlider, &QSlider::valueChanged, m_previewZoomSlider, &QSlider::setValue);
        connect(m_previewZoomSlider, &QSlider::valueChanged, this, [this](int value) {
            m_barZoomSlider->setValue(value);
            m_barZoomLabel->setText(QStringLiteral("%1%").arg(value));
        });
        connect(fitButton, &QPushButton::clicked, this, &MainWindow::fitPreviewToView);

        // The columns beside the preview can be put away for more room.
        m_leftPanelButton = new QPushButton(tr("Folders"), m_previewPanel);
        m_rightPanelButton = new QPushButton(tr("Settings"), m_previewPanel);
        m_leftPanelButton->setCheckable(true);
        m_rightPanelButton->setCheckable(true);
        m_leftPanelButton->setToolTip(tr("Shows or hides the folders and the image list."));
        m_rightPanelButton->setToolTip(tr("Shows or hides the exposure tools and the settings."));
        connect(m_leftPanelButton, &QPushButton::clicked, this,
                [this](bool visible) { setSidePanelsVisible(visible, m_rightPanelVisible); });
        connect(m_rightPanelButton, &QPushButton::clicked, this,
                [this](bool visible) { setSidePanelsVisible(m_leftPanelVisible, visible); });

        QHBoxLayout *compareBar = new QHBoxLayout;
        compareBar->setContentsMargins(6, 4, 6, 0);
        compareBar->addWidget(m_leftPanelButton);
        compareBar->addSpacing(12);
        compareBar->addWidget(m_previewViewButton);
        compareBar->addWidget(m_gridViewButton);
        compareBar->addSpacing(12);
        compareBar->addWidget(m_compareControls);
        compareBar->addWidget(m_gridControls);
        compareBar->addStretch(1);
        compareBar->addWidget(m_zoomControls, 1);
        compareBar->addSpacing(12);
        compareBar->addWidget(m_rightPanelButton);

        // The tile view shows the entries of the image list and shares its
        // selection, so both always agree.
        m_tileDelegate = new ThumbnailTileDelegate(Qt::UserRole, kItemThumbnailRole,
                                                   kItemDevelopSettingsRole, kItemMissingRole,
                                                   kItemRatingRole, kItemLabelRole, this);
        m_tileDelegate->setLockedRole(kItemLockedRole);
        m_gridView = new QListView(m_previewPanel);
        m_gridView->setModel(m_fileList->model());
        m_gridView->setSelectionModel(m_fileList->selectionModel());
        m_gridView->setSelectionMode(QAbstractItemView::ExtendedSelection);
        connect(m_fileList, &QListWidget::itemSelectionChanged, this,
                &MainWindow::updateCatalogPanel);
        m_gridView->setItemDelegate(m_tileDelegate);
        m_gridView->setViewMode(QListView::IconMode);
        m_gridView->setResizeMode(QListView::Adjust);
        m_gridView->setMovement(QListView::Static);
        m_gridView->setUniformItemSizes(true);
        m_gridView->setSpacing(4);
        m_gridView->setMouseTracking(true);
        m_gridView->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_gridView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_gridView->setContextMenuPolicy(Qt::CustomContextMenu);
        {
            QPalette gridPalette = m_gridView->palette();
            gridPalette.setColor(QPalette::Base, QColor(0x20, 0x20, 0x20));
            gridPalette.setColor(QPalette::Text, QColor(0xd0, 0xd0, 0xd0));
            m_gridView->setPalette(gridPalette);
        }
        const auto openPreview = [this](const QModelIndex &index) {
            if (index.isValid()) {
                m_fileList->setCurrentRow(index.row());
                setCenterView(CenterView::Preview);
            }
        };
        connect(m_gridView, &QListView::doubleClicked, this, openPreview);
        connect(m_gridView, &QListView::activated, this, openPreview);
        connect(m_gridView, &QWidget::customContextMenuRequested, this,
                [this](const QPoint &position) {
                    const QModelIndex index = m_gridView->indexAt(position);
                    if (index.isValid()) {
                        showImageContextMenu(listItemPath(m_fileList->item(index.row())),
                                             m_gridView->viewport()->mapToGlobal(position));
                    }
                });

        m_originalPane = new QWidget(m_previewPanel);
        QVBoxLayout *originalLayout = new QVBoxLayout(m_originalPane);
        originalLayout->setContentsMargins(0, 0, 0, 0);
        originalLayout->setSpacing(2);
        m_originalPaneLabel = new QLabel(tr("Original"), m_originalPane);
        m_originalPaneLabel->setAlignment(Qt::AlignCenter);
        originalLayout->addWidget(m_originalPaneLabel);
        originalLayout->addWidget(m_originalScrollArea, 1);

        QWidget *editedPane = new QWidget(m_previewPanel);
        QVBoxLayout *editedLayout = new QVBoxLayout(editedPane);
        editedLayout->setContentsMargins(0, 0, 0, 0);
        editedLayout->setSpacing(2);
        m_editedPaneLabel = new QLabel(tr("Edited"), editedPane);
        m_editedPaneLabel->setAlignment(Qt::AlignCenter);
        editedLayout->addWidget(m_editedPaneLabel);
        editedLayout->addWidget(m_previewScrollArea, 1);

        // Equal stretch keeps both views the same size, so their scroll
        // ranges match.
        QWidget *previewPage = new QWidget(m_previewPanel);
        QHBoxLayout *panesLayout = new QHBoxLayout(previewPage);
        panesLayout->setContentsMargins(0, 0, 0, 0);
        panesLayout->setSpacing(4);
        panesLayout->addWidget(m_originalPane, 1);
        panesLayout->addWidget(editedPane, 1);

        QVBoxLayout *panelLayout = new QVBoxLayout(m_previewPanel);
        panelLayout->setContentsMargins(0, 0, 0, 0);
        panelLayout->setSpacing(4);
        panelLayout->addLayout(compareBar);
        m_centerStack = new QStackedWidget(m_previewPanel);
        m_centerStack->addWidget(previewPage);
        m_centerStack->addWidget(m_gridView);
        panelLayout->addWidget(m_centerStack, 1);
    }

    // Folder selection of the single-window layout: choosing a folder lists
    // its raw files.
    m_folderPanel = new FolderPanel(this);
    connect(m_folderPanel, &FolderPanel::folderSelected, this, &MainWindow::loadFolder);
    connect(m_folderPanel, &FolderPanel::catalogSelected, this, [this](bool clicked) {
        // A click on the selected entry brings the catalog back after a search.
        if (!clicked || !m_catalogView) {
            showCatalog();
        }
    });
    m_tileWindowTimer = new QTimer(this);
    m_tileWindowTimer->setSingleShot(true);
    m_tileWindowTimer->setInterval(60);
    connect(m_tileWindowTimer, &QTimer::timeout, this, &MainWindow::updateTileWindow);
    const auto tileWindowChanged = [this]() {
        if (m_catalogView) {
            m_tileWindowTimer->start();
        }
    };
    connect(m_gridView->verticalScrollBar(), &QScrollBar::valueChanged, this, tileWindowChanged);
    connect(m_gridView->verticalScrollBar(), &QScrollBar::rangeChanged, this, tileWindowChanged);
    // New files in the listed folder show up by themselves. A copy takes a
    // while, so the folder is looked at again a moment after each change.
    m_folderWatcher = new QFileSystemWatcher(this);
    m_folderRescanTimer = new QTimer(this);
    m_folderRescanTimer->setSingleShot(true);
    m_folderRescanTimer->setInterval(kFolderRescanDelayMs);
    connect(m_folderWatcher, &QFileSystemWatcher::directoryChanged, m_folderRescanTimer,
            QOverload<>::of(&QTimer::start));
    connect(m_folderRescanTimer, &QTimer::timeout, this, &MainWindow::rescanFolder);

    m_exposureToolsWindow->hide();
    m_showExposureToolsCheckBox->setToolTip(
        tr("Show or hide the floating Exposure Tools window (Histogram, "
           "RGB/Luma Waveform)."));

    QPushButton *addFilesButton = new QPushButton(tr("Add RAF Files..."), this);
    QPushButton *removeFilesButton = new QPushButton(tr("Remove Selected"), this);
    QPushButton *removeAllFilesButton = new QPushButton(tr("Remove All"), this);
    QPushButton *selectFolderButton = new QPushButton(tr("Select"), this);
    m_selectOutputFolderButton = selectFolderButton;
    m_outputInSourceFolderCheckBox = new QCheckBox(tr("Same folder as the image"), this);
    m_outputInSourceFolderCheckBox->setToolTip(
        tr("Convert and Export RAF write next to the image they are made from, "
           "instead of into the output folder."));
    m_outputInSourceFolderCheckBox->setChecked(
        appSettings().value(QStringLiteral("convert/outputInSourceFolder"), false).toBool());
    connect(m_outputInSourceFolderCheckBox, &QCheckBox::toggled, this, [this](bool checked) {
        appSettings().setValue(QStringLiteral("convert/outputInSourceFolder"), checked);
        updateControls(m_busy);
    });
    // The output folder is kept from one start to the next.
    m_outputFolder->setText(appSettings().value(QStringLiteral("convert/outputFolder")).toString());
    connect(m_outputFolder, &QLineEdit::textChanged, this, [](const QString &folder) {
        appSettings().setValue(QStringLiteral("convert/outputFolder"), folder.trimmed());
    });
    QLabel *warmupNoteLabel = new QLabel(
        tr("Note: the first preview or conversion for a RAF file is slower because the app has to decode and cache the raw data."),
        this);
    m_rTransitionStartSlider->setRange(0, 100);
    m_rTransitionStartSlider->setValue(kDefaultStartSliderValue);
    m_rTransitionStartSlider->setToolTip(
        tr("S brightness (as a percentage of the channel white point) at which the S->R merge begins. "
           "Pixels darker than this are pure S.\n\n"
           "The slider is non-linear: 0..80 maps to start=0..0.9985 linearly, "
           "and 80..100 is a smoothstep that lets you reach start=1.0 (pure S, no R detail) "
           "with fine control. Position 100 means no merge at all."));
    // Transition width slider minimum is 1 (not 0) so the merge curve
    // is always visible and there's always a real transition region.
    m_rTransitionDelaySlider->setRange(1, 100);
    m_rTransitionDelaySlider->setValue(kDefaultDelaySliderValue);
    m_rTransitionDelaySlider->setToolTip(
        tr("Width of the S->R transition in S-brightness units. 1 = the narrowest "
           "transition the UI allows, 100 = the widest transition the algorithm "
           "allows (0.40 of the S range). The end of the transition is clamped so "
           "it never exceeds the maximum S brightness."));
    m_rTransitionSmoothnessSlider->setRange(0, 100);
    m_rTransitionSmoothnessSlider->setValue(kDefaultSmoothnessSliderValue);
    m_rTransitionSmoothnessSlider->setToolTip(
        tr("Eases the shape of the merge: 0 = a straight line, 100 = a sharp "
           "exponential ramp that approaches a 90 degree shoulder."));
    m_rLumaNoiseReductionSlider->setRange(0, 100);
    m_rLumaNoiseReductionSlider->setValue(0);
    m_rLumaNoiseReductionSlider->setToolTip(
        tr("Noise reduction of the R pixels before merging, scaled to their measured "
           "noise. 0 = off. Stronger settings smooth recovered highlights more, and it "
           "also applies to the DNG."));
    m_chromaNoiseReductionSlider->setRange(0, 100);
    m_chromaNoiseReductionSlider->setValue(50);
    m_chromaNoiseReductionSlider->setToolTip(
        tr("Removes color noise and color blotches. The noise is measured on each shot, "
           "so the same setting suits every ISO and brightness. 50 is the statistically "
           "best strength. 0 = off. Applies to the preview and its exports, not the DNG."));
    m_previewZoomSlider->setRange(5, 400);
    m_previewZoomSlider->setValue(kDefaultPreviewZoomSliderValue);
    m_whiteBalancePickerButton->setCheckable(true);
    m_whiteBalancePickerButton->setToolTip(
        tr("Turn on the picker, move the box over a neutral gray area, use the "
           "mouse wheel to resize it, and left-click to set white balance and tint."));
    m_previewRotationCombo->addItem(tr("Normal"), 0);
    m_previewRotationCombo->addItem(tr("Rotate 90 CW"), 90);
    m_previewRotationCombo->addItem(tr("Rotate 180"), 180);
    m_previewRotationCombo->addItem(tr("Rotate 90 CCW"), 270);
    m_previewMethodGroup->addButton(m_previewMethodReconstructionButton, static_cast<int>(PreviewMethod::Reconstruction));
    m_previewMethodGroup->addButton(m_previewMethodAmazeButton, static_cast<int>(PreviewMethod::AmazeDebayer));
    m_previewMethodAmazeButton->setChecked(true);
    m_previewMethodAmazeButton->setToolTip(
        tr("Demosaics the merged S/R CFA with AMaZE at the native 6 MP of the sensor. "
           "Keeps fine color detail best. Previews and exports are 6 MP."));
    {
        QHBoxLayout *methodLayout = new QHBoxLayout(m_previewMethodRow);
        methodLayout->setContentsMargins(0, 0, 0, 0);
        methodLayout->addWidget(m_previewMethodReconstructionButton);
        methodLayout->addWidget(m_previewMethodAmazeButton);
        methodLayout->addStretch();
    }
    m_correctPreviewOutliersCheckBox->setChecked(false);
    m_correctPreviewOutliersCheckBox->setToolTip(
        tr("Correct only strongly isolated light or dark pixels in the finished "
           "16-bit preview. Other pixels remain unchanged. Affects the live "
           "preview and JPEG/TIFF preview exports, not DNG."));
    m_autoPreviewCheckBox->setChecked(kDefaultAutoPreview);
    m_exportPlaneImagesCheckBox->setChecked(false);
    m_openInRawTherapeeCheckBox->setChecked(
        appSettings().value(QStringLiteral("convert/openInRawTherapee"), false).toBool());
    connect(m_openInRawTherapeeCheckBox, &QCheckBox::toggled, this, [](bool checked) {
        appSettings().setValue(QStringLiteral("convert/openInRawTherapee"), checked);
    });
    // Several images can be selected, to set their catalog data together. The
    // preview and the develop settings follow the current one.
    m_fileList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_fileList->setIconSize(QSize(96, 96));
    m_fileList->setUniformItemSizes(false);
    m_fileList->setWordWrap(true);
    m_fileList->setAcceptDrops(true);
    m_fileList->setDropIndicatorShown(true);
    m_previewLabel->setMinimumSize(480, 480);
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setStyleSheet(QString::fromLatin1(kPreviewCanvasStyle));
    m_previewLabel->setText(tr("Preview not generated."));
    m_previewLabel->setMouseTracking(true);
    m_previewScrollArea->setWidget(m_previewLabel);
    m_previewScrollArea->setWidgetResizable(false);
    m_previewScrollArea->viewport()->installEventFilter(this);
    m_previewLabel->installEventFilter(this);
    m_previewWindow->installEventFilter(this);
    m_statusClearTimer->setSingleShot(true);
    m_autoPreviewTimer->setSingleShot(true);
    m_autoPreviewTimer->setInterval(250);
    // The next image is developed once the selected one has been on screen
    // for a moment, to stay out of the way of changes made right after it shows.
    m_prefetchTimer = new QTimer(this);
    m_prefetchTimer->setSingleShot(true);
    m_prefetchTimer->setInterval(400);
    connect(m_prefetchTimer, &QTimer::timeout, this, &MainWindow::startPrefetch);
    m_exposureScopeTimer->setSingleShot(true);
    // 75 ms is fast enough to feel live (≈13 Hz) while reducing the
    // number of full-image applyDisplayAdjustments() rebuilds per
    // slider drag from 30+ to ~13. On a Raspberry Pi this is the
    // difference between the Exposure slider feeling sluggish and
    // feeling responsive while the scopes window is open.
    m_exposureScopeTimer->setInterval(75);
    warmupNoteLabel->setWordWrap(true);
    warmupNoteLabel->setStyleSheet(QStringLiteral("color:#808080;"));

    // Configure spinboxes to work with sliders
    // Start spinbox: 0 to 100 (slider position, NOT the actual start
    // value: the slider is non-linear, see slider tooltip for details).
    m_rTransitionStartSpinBox->setRange(0, 100);
    m_rTransitionStartSpinBox->setValue(kDefaultStartSliderValue);
    m_rTransitionStartSpinBox->setSingleStep(1);
    m_rTransitionStartSpinBox->setSuffix(QStringLiteral("%"));
    m_rTransitionStartSpinBox->setToolTip(
        tr("Slider position (0-100), not the actual S brightness. "
           "The mapping is non-linear: 0..80 = start 0..0.9985, "
           "80..100 = start 0.9985..1.0 (smoothstep)."));
    // Delay spinbox: 1 to 100 (matches the slider minimum)
    m_rTransitionDelaySpinBox->setRange(1, 100);
    m_rTransitionDelaySpinBox->setValue(kDefaultDelaySliderValue);
    m_rTransitionDelaySpinBox->setSingleStep(1);
    
    // Smoothness spinbox: 0 to 100 (represents 0.00 to 1.00)
    m_rTransitionSmoothnessSpinBox->setRange(0, 100);
    m_rTransitionSmoothnessSpinBox->setValue(kDefaultSmoothnessSliderValue);
    m_rTransitionSmoothnessSpinBox->setSingleStep(1);

    // R luma NR spinbox: 0 to 100 (represents 0.00 to 1.00)
    m_rLumaNoiseReductionSpinBox->setRange(0, 100);
    m_rLumaNoiseReductionSpinBox->setValue(0);
    m_rLumaNoiseReductionSpinBox->setSingleStep(1);
    m_chromaNoiseReductionSpinBox->setRange(0, 100);
    m_chromaNoiseReductionSpinBox->setValue(50);
    m_chromaNoiseReductionSpinBox->setSingleStep(1);

    // Zoom spinbox: 5% to 400%
    m_previewZoomSpinBox->setRange(5, 400);
    m_previewZoomSpinBox->setValue(kDefaultPreviewZoomSliderValue);
    m_previewZoomSpinBox->setSuffix(QStringLiteral("%"));
    m_previewZoomSpinBox->setSingleStep(5);
    



    




    
    
    

    // The button rows are grids, so applyLayoutMode() can wrap them for the
    // narrow left column of the single-window layout.
    m_fileButtons = {addFilesButton, removeFilesButton, removeAllFilesButton};
    m_convertButtons = {m_convertCurrentButton, m_convertAllButton, m_exportRafButton,
                        m_exportAllRafButton, m_exportPlaneImagesCheckBox,
                        m_openInRawTherapeeCheckBox};
    m_fileButtonsLayout = new QGridLayout;
    m_convertButtonsLayout = new QGridLayout;

    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(tr("Search the catalog"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setToolTip(
        tr("Finds images in all folders the catalog knows. Type words and press Return; "
           "every word has to match the file name, folder, a keyword, the camera, the lens "
           "or the date (2011-07). rating:3 asks for at least three stars, label:red for "
           "a color label, iso:400 for that ISO. Clear the field to return to the folder."));
    connect(m_searchEdit, &QLineEdit::returnPressed, this,
            [this]() { runSearch(m_searchEdit->text()); });
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (text.isEmpty() && m_searchActive) {
            endSearch();
        }
    });
    m_catalogFlushTimer = new QTimer(this);
    m_catalogFlushTimer->setSingleShot(true);
    m_catalogFlushTimer->setInterval(kCatalogFlushDelayMs);
    connect(m_catalogFlushTimer, &QTimer::timeout, this, [this]() { m_catalog.flush(); });

    QVBoxLayout *leftLayout = new QVBoxLayout;
    leftLayout->addWidget(m_searchEdit);
    leftLayout->addLayout(m_fileButtonsLayout);
    leftLayout->addWidget(m_fileList, 1);
    leftLayout->addLayout(m_convertButtonsLayout);

    // Transition controls group box (collapsible via the group's built-in checkable title)
    QGroupBox *transitionGroup = new QGroupBox(tr("Transition Settings"), this);
    transitionGroup->setCheckable(true);
    const bool transitionExpandedDefault = true;
    transitionGroup->setChecked(appSettings().value(
        QStringLiteral("ui/transitionGroupExpanded"), transitionExpandedDefault).toBool());
    QFormLayout *transitionLayout = new QFormLayout(transitionGroup);

    QHBoxLayout *startLayout = new QHBoxLayout;
    startLayout->addWidget(m_rTransitionStartSlider, 1);
    startLayout->addWidget(m_rTransitionStartSpinBox, 0);
    transitionLayout->addRow(tr("Merge start:"), startLayout);

    QHBoxLayout *delayLayout = new QHBoxLayout;
    delayLayout->addWidget(m_rTransitionDelaySlider, 1);
    delayLayout->addWidget(m_rTransitionDelaySpinBox, 0);
    transitionLayout->addRow(tr("Transition width:"), delayLayout);

    QHBoxLayout *smoothnessLayout = new QHBoxLayout;
    smoothnessLayout->addWidget(m_rTransitionSmoothnessSlider, 1);
    smoothnessLayout->addWidget(m_rTransitionSmoothnessSpinBox, 0);
    transitionLayout->addRow(tr("Smoothness:"), smoothnessLayout);

    QHBoxLayout *lumaNRLayout = new QHBoxLayout;
    lumaNRLayout->addWidget(m_rLumaNoiseReductionSlider, 1);
    lumaNRLayout->addWidget(m_rLumaNoiseReductionSpinBox, 0);
    transitionLayout->addRow(tr("R noise reduction:"), lumaNRLayout);

    QLabel *transitionCurveLabel = new QLabel(tr("Merge curve:"), this);
    transitionLayout->addRow(transitionCurveLabel, m_transitionCurveWidget);

    // When the user toggles the Transition Settings group's checkbox, hide
    // (or show) the group's children and clamp the collapsed height so the
    // title bar stays visible without leaving a large empty frame behind.
    auto setTransitionChildrenVisible = [transitionGroup](bool visible) {
        // Walk every item in the form layout (rows can contain either a
        // widget or a nested layout holding the actual widgets).
        for (int i = 0; i < transitionGroup->layout()->count(); ++i) {
            QLayoutItem *item = transitionGroup->layout()->itemAt(i);
            if (!item) {
                continue;
            }
            if (QWidget *widget = item->widget()) {
                widget->setVisible(visible);
            } else if (QLayout *nested = item->layout()) {
                for (int j = 0; j < nested->count(); ++j) {
                    if (QWidget *inner = nested->itemAt(j)->widget()) {
                        inner->setVisible(visible);
                    }
                }
            }
        }
    };

    auto updateTransitionGroupHeight = [transitionGroup](bool expanded) {
        if (expanded) {
            transitionGroup->setMaximumHeight(QWIDGETSIZE_MAX);
        } else {
            transitionGroup->setMaximumHeight(collapsedGroupBoxHeight(transitionGroup));
        }
        transitionGroup->updateGeometry();
        if (QWidget *parent = transitionGroup->parentWidget()) {
            if (QLayout *parentLayout = parent->layout()) {
                parentLayout->invalidate();
                parentLayout->activate();
            }
        }
    };

    connect(transitionGroup, &QGroupBox::toggled, this, [setTransitionChildrenVisible,
                                                         updateTransitionGroupHeight](bool checked) {
        appSettings().setValue(QStringLiteral("ui/transitionGroupExpanded"), checked);
        setTransitionChildrenVisible(checked);
        updateTransitionGroupHeight(checked);
    });

    // Apply the initial state (which may have been restored from settings).
    updateTransitionGroupHeight(transitionGroup->isChecked());
    if (!transitionGroup->isChecked()) {
        setTransitionChildrenVisible(false);
    }

    // Preview controls group box (wrapped in scrollable area)
    QGroupBox *previewGroup = new QGroupBox(tr("Preview Controls"), this);
    QFormLayout *previewControlsLayout = new QFormLayout(previewGroup);

    // First control: toggle that shows or hides the floating Exposure Tools
    // window (Histogram, Waveform).
    previewControlsLayout->addRow(m_showExposureToolsCheckBox);

    previewControlsLayout->addRow(tr("Method:"), m_previewMethodRow);

    const auto addDevelopGroup = [&](const QString &title) {
        QFrame *frame = new QFrame(this);
        frame->setObjectName(QStringLiteral("developGroupFrame"));
        frame->setFrameShape(QFrame::StyledPanel);
        frame->setStyleSheet(QStringLiteral(
            "QFrame#developGroupFrame {"
            "  background: rgba(255,255,255,0.03);"
            "  border: 1px solid rgba(255,255,255,0.08);"
            "  border-radius: 4px;"
            "  margin: 0px;"
            "  padding: 4px;"
            "}"));
        QVBoxLayout *layout = new QVBoxLayout(frame);
        layout->setContentsMargins(4, 4, 4, 4);
        layout->setSpacing(4);
        QLabel *titleLabel = new QLabel(title, this);
        titleLabel->setStyleSheet(QStringLiteral(
            "color: #b0b0b0; font-weight: bold; font-size: 10px;"));
        layout->addWidget(titleLabel);
        previewControlsLayout->addRow(frame);
        return layout;
    };

    QVBoxLayout *toneLayout = addDevelopGroup(tr("Tone"));
    addDevelopControl(Develop::Exposure, "developExposure", tr("Exposure:"),
                      tr("Exposure compensation in stops. 0 is the exposure as shot."),
                      -500, 500, 0, 100.0, 2, toneLayout);
    addDevelopControl(Develop::Contrast, "developContrast", tr("Contrast:"),
                      tr("Steepens or flattens the midtones around middle gray."),
                      -100, 100, 0, 1.0, 0, toneLayout);
    addDevelopControl(Develop::Highlights, "developHighlights", tr("Highlights:"),
                      tr("Negative values bring the bright areas down, revealing the "
                         "detail held by the R photosites. Local contrast is kept."),
                      -100, 100, 0, 1.0, 0, toneLayout);
    addDevelopControl(Develop::Shadows, "developShadows", tr("Shadows:"),
                      tr("Positive values lift the dark areas while keeping local "
                         "contrast. The lift fades out below the sensor noise floor."),
                      -100, 100, 0, 1.0, 0, toneLayout);
    addDevelopControl(Develop::Whites, "developWhites", tr("Whites:"),
                      tr("Moves the point where tones roll off into white."),
                      -100, 100, 0, 1.0, 0, toneLayout);
    addDevelopControl(Develop::Blacks, "developBlacks", tr("Blacks:"),
                      tr("Sets the black point: negative deepens, positive lifts."),
                      -100, 100, 0, 1.0, 0, toneLayout);
    addDevelopControl(Develop::Gamma, "developGamma", tr("Gamma:"),
                      tr("Midtone gamma, as in Levels. 1.00 leaves the image unchanged; "
                         "higher values brighten the midtones."),
                      30, 300, 100, 100.0, 2, toneLayout);

    QVBoxLayout *colorLayout = addDevelopGroup(tr("Color"));
    m_temperatureSlider = new QSlider(Qt::Horizontal, this);
    m_temperatureSlider->setRange(0, kTemperatureSliderSteps);
    m_temperatureSlider->setToolTip(
        tr("Color temperature of the light in the scene. Higher values make the image "
           "warmer. The slider moves evenly in perceived color, not in Kelvin."));
    m_temperatureSpinBox = new QSpinBox(this);
    m_temperatureSpinBox->setRange(kMinimumKelvin, kMaximumKelvin);
    m_temperatureSpinBox->setSingleStep(50);
    m_temperatureSpinBox->setSuffix(QStringLiteral(" K"));
    m_temperatureSpinBox->setGroupSeparatorShown(false);
    m_temperatureSpinBox->setLocale(QLocale::C);
    m_temperatureAsShotButton = new QPushButton(tr("As Shot"), this);
    m_temperatureAsShotButton->setToolTip(tr("Returns to the white balance of the camera."));
    {
        QHBoxLayout *row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(4);
        QLabel *rowLabel = new QLabel(tr("Temperature:"), this);
        rowLabel->setMinimumWidth(90);
        row->addWidget(rowLabel);
        row->addWidget(m_temperatureSlider, 1);
        row->addWidget(m_temperatureSpinBox, 0);
        row->addWidget(m_temperatureAsShotButton, 0);
        colorLayout->addLayout(row);
    }
    connect(m_temperatureSlider, &QSlider::valueChanged, this, [this](int position) {
        setTemperatureKelvin(kelvinFromSlider(position));
        onDevelopChanged();
    });
    connect(m_temperatureSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int kelvin) {
        setTemperatureKelvin(kelvin);
        onDevelopChanged();
    });
    connect(m_temperatureAsShotButton, &QPushButton::clicked, this, [this]() {
        setTemperatureKelvin(0);
        onDevelopChanged();
    });
    setTemperatureKelvin(0);
    addDevelopControl(Develop::Tint, "developTint", tr("Tint:"),
                      tr("Relative to the white balance as shot. Positive is more magenta."),
                      -100, 100, 0, 1.0, 0, colorLayout);
    QHBoxLayout *pickerRow = new QHBoxLayout;
    pickerRow->setContentsMargins(0, 0, 0, 0);
    pickerRow->setSpacing(4);
    QLabel *pickerLabel = new QLabel(tr("WB picker:"), this);
    pickerLabel->setMinimumWidth(90);
    pickerRow->addWidget(pickerLabel);
    pickerRow->addWidget(m_whiteBalancePickerButton, 0);
    pickerRow->addStretch();
    colorLayout->addLayout(pickerRow);
    addDevelopControl(Develop::Vibrance, "developVibrance", tr("Vibrance:"),
                      tr("Raises muted colors most and protects skin tones."),
                      -100, 100, 0, 1.0, 0, colorLayout);
    addDevelopControl(Develop::Saturation, "developSaturation", tr("Saturation:"),
                      tr("Scales all colors evenly, at constant lightness."),
                      -100, 100, 0, 1.0, 0, colorLayout);

    QVBoxLayout *highlightLayout = addDevelopGroup(tr("Highlight reconstruction"));
    m_reconstructCheckBox = new QCheckBox(tr("Rebuild saturated highlights"), this);
    m_reconstructCheckBox->setChecked(true);
    m_reconstructToolTip =
        tr("Where even the R photosites saturated, rebuilds the capped channels from "
           "the others. Turn it off to see what the sensor recorded.");
    m_reconstructCheckBox->setToolTip(m_reconstructToolTip);
    highlightLayout->addWidget(m_reconstructCheckBox);
    connect(m_reconstructCheckBox, &QCheckBox::toggled, this, [this](bool) {
        onDevelopChanged();
    });
    addDevelopControl(Develop::ReconstructThreshold, "developReconstructThreshold",
                      tr("Threshold:"),
                      tr("How close to the measured sensor ceiling, in percent, the repair "
                         "begins. Lower it if pink edges remain; raise it if bright "
                         "colors near the ceiling lose saturation."),
                      80, 99, 92, 1.0, 0, highlightLayout);
    addDevelopControl(Develop::ReconstructNeutralize, "developReconstructNeutralize",
                      tr("Neutralize:"),
                      tr("How far areas with two or more saturated channels go toward "
                         "white. 0 keeps the recorded hue; 100 gives pure white."),
                      0, 100, 60, 1.0, 0, highlightLayout);

    QVBoxLayout *detailLayout = addDevelopGroup(tr("Detail"));
    addDevelopControl(Develop::SharpenAmount, "developSharpenAmount", tr("Sharpening:"),
                      tr("Luminance sharpening of the finished image. It eases off in "
                         "deep shadows and in highlights that come from the noisier "
                         "R photosites."),
                      0, 100, 0, 1.0, 0, detailLayout);
    // The mask the sharpening compares each pixel with.
    m_sharpenMaskCombo = new QComboBox(this);
    m_sharpenMaskCombo->addItem(tr("Classic (1 pixel)"), false);
    m_sharpenMaskCombo->addItem(tr("Gaussian"), true);
    m_sharpenMaskCombo->setToolTip(
        tr("Classic compares each pixel with its four neighbors, a fixed radius of about "
           "one pixel. Gaussian compares it with a soft blur of the radius set below, "
           "which lifts detail that is wider than a pixel."));
    {
        QHBoxLayout *row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(4);
        QLabel *rowLabel = new QLabel(tr("Mask:"), this);
        rowLabel->setMinimumWidth(90);
        row->addWidget(rowLabel);
        row->addWidget(m_sharpenMaskCombo, 0);
        row->addStretch();
        detailLayout->addLayout(row);
    }
    addDevelopControl(Develop::SharpenRadius, "developSharpenRadius", tr("Radius:"),
                      tr("Radius of the Gaussian mask, in pixels of the native 6 MP image; "
                         "for the 12 MP reconstruction it is converted, so the same value "
                         "sharpens the same detail. Larger values lift coarser detail and "
                         "show more when the image is viewed reduced; with strong "
                         "sharpening they leave halos along edges."),
                      5, 30, 10, 10.0, 1, detailLayout);
    connect(m_sharpenMaskCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) {
                updateSharpenControls();
                onDevelopChanged();
            });

    // Noise reduction works on the scene, so a change develops the preview again
    // (the develop itself is reused; only the filter runs).
    m_lumaNoiseReductionSlider = new QSlider(Qt::Horizontal, this);
    m_lumaNoiseReductionSlider->setRange(0, 100);
    m_lumaNoiseReductionSlider->setValue(50);
    m_lumaNoiseReductionSlider->setToolTip(
        tr("Reduces luminance grain while keeping texture and edges. The noise is "
           "measured on each shot, so the same setting suits every ISO and brightness. "
           "50 is the statistically best strength; lower values keep more fine texture. "
           "0 = off. Applies to the preview and its exports, not the DNG."));
    m_lumaNoiseReductionSpinBox = new QSpinBox(this);
    m_lumaNoiseReductionSpinBox->setRange(0, 100);
    m_lumaNoiseReductionSpinBox->setValue(50);
    m_lumaNoiseReductionSpinBox->setSingleStep(1);
    const auto addNoiseRow = [&](const QString &label, QSlider *slider, QSpinBox *spinBox) {
        QHBoxLayout *row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(4);
        QLabel *rowLabel = new QLabel(label, this);
        rowLabel->setMinimumWidth(90);
        rowLabel->setToolTip(slider->toolTip());
        row->addWidget(rowLabel);
        row->addWidget(slider, 1);
        row->addWidget(spinBox, 0);
        detailLayout->addLayout(row);
    };
    addNoiseRow(tr("Noise (luma):"), m_lumaNoiseReductionSlider, m_lumaNoiseReductionSpinBox);
    addNoiseRow(tr("Noise (color):"), m_chromaNoiseReductionSlider, m_chromaNoiseReductionSpinBox);

    previewControlsLayout->addRow(tr("Rotation:"), m_previewRotationCombo);
    
    QHBoxLayout *zoomLayout = new QHBoxLayout;
    zoomLayout->addWidget(m_previewZoomSlider, 1);
    zoomLayout->addWidget(m_previewZoomSpinBox, 0);
    previewControlsLayout->addRow(tr("Zoom:"), zoomLayout);
    
    previewControlsLayout->addRow(m_correctPreviewOutliersCheckBox);

    m_removeDefectsCheckBox = new QCheckBox(tr("Remove dead pixels (F200EXR)"), this);
    m_removeDefectsCheckBox->setChecked(true);
    m_removeDefectsCheckBox->setToolTip(
        tr("Replaces dead and hot photosites from their neighbours before demosaicing: "
           "the ones in the saved map of this camera body, and clear cases found on the "
           "shot. Also applies to EXR DR DNGs."));
    previewControlsLayout->addRow(m_removeDefectsCheckBox);
    m_markDefectButton = new QPushButton(tr("Mark dead pixel"), this);
    m_markDefectButton->setCheckable(true);
    m_markDefectButton->setToolTip(
        tr("Click on a dot in the preview to add it to the dead pixel map of this camera "
           "body. The map is saved and applied to every shot of that camera. Zoom in to "
           "100% or more to hit it."));
    m_learnDefectsButton = new QPushButton(tr("Find in listed files"), this);
    m_learnDefectsButton->setToolTip(
        tr("Looks at all listed F200EXR files and adds to each camera's map the photosites "
           "that read high in several of them: those are sensor defects, not detail."));
    m_clearDefectsButton = new QPushButton(tr("Clear map"), this);
    m_clearDefectsButton->setToolTip(tr("Removes the saved dead pixel map of this camera body."));
    {
        QHBoxLayout *row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->addWidget(m_markDefectButton);
        row->addWidget(m_learnDefectsButton);
        row->addWidget(m_clearDefectsButton);
        row->addStretch();
        previewControlsLayout->addRow(row);
    }
    previewControlsLayout->addRow(m_autoPreviewCheckBox);

    // The transition and preview groups scroll together, so the develop
    // sliders keep their room when the exposure tools sit above the settings.
    QWidget *settingsGroups = new QWidget(this);
    QVBoxLayout *settingsGroupsLayout = new QVBoxLayout(settingsGroups);
    settingsGroupsLayout->setContentsMargins(0, 0, 0, 0);
    settingsGroupsLayout->addWidget(transitionGroup);
    settingsGroupsLayout->addWidget(previewGroup);
    settingsGroupsLayout->addStretch();
    // Sliders, spin boxes, and combo boxes would otherwise take the wheel.
    WheelIgnoreFilter *wheelFilter = new WheelIgnoreFilter(this);
    for (QWidget *control : settingsGroups->findChildren<QWidget *>()) {
        if (qobject_cast<QAbstractSlider *>(control) || qobject_cast<QAbstractSpinBox *>(control)
            || qobject_cast<QComboBox *>(control)) {
            control->installEventFilter(wheelFilter);
        }
    }
    QScrollArea *previewScrollArea = new QScrollArea(this);
    m_settingsScrollArea = previewScrollArea;
    previewScrollArea->setWidget(settingsGroups);
    previewScrollArea->setWidgetResizable(true);
    previewScrollArea->setFrameShape(QFrame::NoFrame);
    previewScrollArea->setMinimumHeight(60);  // About 2 slider rows tall
    previewScrollArea->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);

    // Make transition group prefer its natural size horizontally, but allow
    // it to shrink vertically (so it can fully collapse when toggled off
    // instead of keeping the platform's empty frame area).
    transitionGroup->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

    QHBoxLayout *outputFolderLayout = new QHBoxLayout;
    outputFolderLayout->addWidget(m_outputFolder);
    outputFolderLayout->addWidget(selectFolderButton);

    QFormLayout *optionsLayout = new QFormLayout;
    optionsLayout->addRow(tr("Output folder:"), outputFolderLayout);
    optionsLayout->addRow(QString(), m_outputInSourceFolderCheckBox);
    optionsLayout->addRow(previewScrollArea);

    QHBoxLayout *presetLayout = new QHBoxLayout;
    presetLayout->setContentsMargins(0, 0, 0, 0);
    presetLayout->setSpacing(4);
    presetLayout->addWidget(m_presetCombo, 1);
    presetLayout->addWidget(m_savePresetButton);
    presetLayout->addWidget(m_resetPresetButton);
    optionsLayout->addRow(tr("Preset:"), presetLayout);

    QVBoxLayout *rightLayout = new QVBoxLayout;
    rightLayout->addLayout(optionsLayout);
    QHBoxLayout *previewButtonsLayout = new QHBoxLayout;
    previewButtonsLayout->addWidget(m_showPreviewButton);
    previewButtonsLayout->addWidget(m_previewButton);
    previewButtonsLayout->addWidget(m_exportPreviewButton);
    m_showExposureToolsButton = new QPushButton(tr("Show Exposure Tools"), this);
    previewButtonsLayout->addWidget(m_showExposureToolsButton);
    rightLayout->addLayout(previewButtonsLayout);
    rightLayout->addWidget(warmupNoteLabel);

    // Create container widgets for the splitter
    QWidget *leftContainer = new QWidget(this);
    leftContainer->setLayout(leftLayout);
    QWidget *rightContainer = new QWidget(this);
    rightContainer->setLayout(rightLayout);
    rightContainer->setMinimumWidth(460);
    
    // The main splitter holds the left and the right column, and between
    // them the preview panel in the single-window layout. applyLayoutMode()
    // arranges it.
    m_leftSplitter = new QSplitter(Qt::Vertical, this);
    m_leftSplitter->addWidget(m_folderPanel);
    m_leftSplitter->addWidget(leftContainer);
    m_leftSplitter->setStretchFactor(0, 1);
    m_leftSplitter->setStretchFactor(1, 1);
    m_rightSplitter = new QSplitter(Qt::Vertical, this);
    m_rightSplitter->addWidget(rightContainer);
    m_mainSplitter = new QSplitter(Qt::Horizontal, this);
    m_mainSplitter->addWidget(m_leftSplitter);
    m_catalogPanel = new CatalogPanel(this);
    m_rightColumn = new QStackedWidget(this);
    m_rightColumn->addWidget(m_rightSplitter);
    m_rightColumn->addWidget(m_catalogPanel);
    m_mainSplitter->addWidget(m_rightColumn);
    const auto updateItems = [this](const QString &key) {
        for (int row = 0; row < m_fileList->count(); ++row) {
            if (m_fileList->item(row)->data(kItemLibraryKeyRole).toString() == key) {
                applyCatalogRecord(m_fileList->item(row));
            }
        }
        scheduleCatalogFlush();
    };
    connect(m_catalogPanel, &CatalogPanel::ratingChanged, this,
            [this, updateItems](const QStringList &keys, int rating) {
                for (const QString &key : keys) {
                    m_catalog.setRating(key, rating);
                    updateItems(key);
                }
            });
    connect(m_catalogPanel, &CatalogPanel::labelChanged, this,
            [this, updateItems](const QStringList &keys, const QString &label) {
                for (const QString &key : keys) {
                    m_catalog.setLabel(key, label);
                    updateItems(key);
                }
            });
    // A keyword is added to, or taken from, every selected image; the other
    // keywords of each image stay as they are.
    const auto changeKeywords = [this, updateItems](const QStringList &keys,
                                                    const QStringList &keywords, bool add) {
        for (const QString &key : keys) {
            const ImageCatalog::Record *record = m_catalog.find(key);
            if (!record) {
                continue;
            }
            QStringList current = record->keywords;
            for (const QString &keyword : keywords) {
                if (add && !current.contains(keyword, Qt::CaseInsensitive)) {
                    current.append(keyword);
                } else if (!add) {
                    current.removeAll(keyword);
                }
            }
            m_catalog.setKeywords(key, current);
            updateItems(key);
        }
        refreshCatalogChoices();
        updateCatalogPanel();
    };
    connect(m_catalogPanel, &CatalogPanel::keywordsAdded, this,
            [changeKeywords](const QStringList &keys, const QStringList &keywords) {
                changeKeywords(keys, keywords, true);
            });
    connect(m_catalogPanel, &CatalogPanel::keywordsRemoved, this,
            [changeKeywords](const QStringList &keys, const QStringList &keywords) {
                changeKeywords(keys, keywords, false);
            });
    connect(m_catalogPanel, &CatalogPanel::searchRequested, this, [this](const QString &query) {
        const QSignalBlocker blocker(m_searchEdit);
        m_searchEdit->setText(query);
        if (!query.isEmpty()) {
            runSearch(query);
        } else if (m_searchActive) {
            endSearch();
        }
    });

    QVBoxLayout *mainLayout = new QVBoxLayout;
    mainLayout->addWidget(m_mainSplitter, 1);
    // Status line, with a bar that shows how far the image list is filled.
    m_listProgress = new QProgressBar(this);
    m_listProgress->setTextVisible(false);
    m_listProgress->hide();
    QHBoxLayout *statusLayout = new QHBoxLayout;
    statusLayout->addWidget(m_statusLabel, 3);
    statusLayout->addWidget(m_listProgress, 1);
    mainLayout->addLayout(statusLayout);
    central->setLayout(mainLayout);

    connect(addFilesButton, &QPushButton::clicked, this, &MainWindow::onAddFiles);
    connect(removeFilesButton, &QPushButton::clicked, this, &MainWindow::onRemoveSelectedFiles);
    connect(removeAllFilesButton, &QPushButton::clicked, this, &MainWindow::onRemoveAllFiles);
    connect(selectFolderButton, &QPushButton::clicked, this, &MainWindow::onSelectOutputFolder);
    connect(m_convertCurrentButton, &QPushButton::clicked, this, &MainWindow::onConvertCurrent);
    connect(m_convertAllButton, &QPushButton::clicked, this, &MainWindow::onConvertAll);
    connect(m_exportRafButton, &QPushButton::clicked, this, [this]() { onExportRaf(false); });
    connect(m_exportAllRafButton, &QPushButton::clicked, this, [this]() { onExportRaf(true); });
    m_exportRafButton->setToolTip(tr("Save the selected FinePix F200EXR RAW as a RAF (S200EXR format), "
                                     "with EXIF and preview from the camera JPEG of the same shot."));
    m_exportAllRafButton->setToolTip(tr("Save every FinePix F200EXR RAW in the list as a RAF."));
    connect(m_showPreviewButton, &QPushButton::clicked, this, &MainWindow::showPreviewWindow);
    connect(m_previewButton, &QPushButton::clicked, this, &MainWindow::onUpdatePreview);
    connect(m_exportPreviewButton, &QPushButton::clicked, this, &MainWindow::onExportPreview);
    connect(m_showExposureToolsButton, &QPushButton::clicked, this, [this]() {
        onShowExposureToolsToggled(true);
        m_showExposureToolsCheckBox->setChecked(true);
    });
    connect(m_showExposureToolsCheckBox, &QCheckBox::toggled, this,
            [this](bool checked) {
                onShowExposureToolsToggled(checked);
                // Persist the toggle state immediately so the user's
                // choice is remembered across sessions, independent of
                // whether they exit the app via the window close button,
                // the menu, or the toggle checkbox itself.
                appSettings().setValue(
                    QStringLiteral("exposureTools/visible"), checked);
            });
    // Re-push the current preview when the user toggles "meter visible area
    // only" so the scopes immediately reflect the new sampling region.
    connect(m_exposureToolsWindow->meterVisibleAreaCheckBox(), &QCheckBox::toggled,
            this, [this](bool) { pushExposureToolsFromCache(); });
    connect(m_fileList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && m_browseRow >= 0 && row != m_browseRow) {
            m_browseStep = row > m_browseRow ? 1 : -1;
        }
        m_browseRow = row;
        m_prefetchTimer->stop();
        // The controls still hold the settings of the image that is left.
        storeDevelopedPreview();
        updateCatalogPanel();
        m_whiteBalancePickerButton->setChecked(false);
        updateImageControls();
        if (isLockedItem(m_fileList->item(row))) {
            // A picture is shown as it is; there is nothing to develop.
            const QString path = listItemPath(m_fileList->item(row));
            if (m_centerView == CenterView::Preview) {
                QImageReader reader(path);
                reader.setAutoTransform(true);
                const QSize size = reader.size();
                if (size.isValid() && std::max(size.width(), size.height()) > kLockedPreviewSize) {
                    reader.setScaledSize(
                        size.scaled(kLockedPreviewSize, kLockedPreviewSize, Qt::KeepAspectRatio));
                }
                const QImage image = reader.read();
                if (!image.isNull()) {
                    if (!m_scene) {
                        m_previewLabel->setMinimumSize(1, 1);
                        m_previewLabel->resize(m_previewScrollArea->maximumViewportSize());
                    }
                    m_previewLabel->setPlaceholder(image, tr("Not a raw file: view only"));
                }
            }
            showStatus(tr("%1 is not a raw file and can only be looked at.")
                           .arg(QFileInfo(path).fileName()));
            updateControls(m_busy);
            return;
        }
        if (isMissingItem(m_fileList->item(row))) {
            // Only its stored preview can be shown.
            PreviewLibrary::Entry entry;
            if (m_centerView == CenterView::Preview
                && m_library.loadByKey(m_fileList->item(row)->data(kItemLibraryKeyRole).toString(),
                                       entry)) {
                if (!m_scene) {
                    m_previewLabel->setMinimumSize(1, 1);
                    m_previewLabel->resize(m_previewScrollArea->maximumViewportSize());
                }
                m_previewLabel->setPlaceholder(entry.preview, tr("Original file missing"));
            }
            showStatus(tr("%1 is no longer in its folder; only its library preview is left.")
                           .arg(QFileInfo(listItemPath(m_fileList->item(row))).fileName()));
            updateControls(m_busy);
            return;
        }
        if (row >= 0) {
            QListWidgetItem *item = m_fileList->item(row);
            if (m_catalogView && item && !item->data(kItemPreviewRotationRole).isValid()) {
                // Selected before its tile was loaded: how the photo is turned
                // is needed now.
                PreviewLibrary::Entry entry;
                if (m_library.isOpen() && m_library.load(listItemPath(item), entry)) {
                    item->setData(kItemPreviewRotationRole, entry.rotation);
                }
            }
            const int metadataRotation = item ? item->data(kItemPreviewRotationRole).toInt() : 0;
            const int rotationIndex = m_previewRotationCombo->findData(metadataRotation);
            const QSignalBlocker blocker(m_previewRotationCombo);
            m_previewRotationCombo->setCurrentIndex(rotationIndex >= 0 ? rotationIndex : 0);
            
            // Load per-image settings for the selected file
            loadImageSettingsForCurrentFile();
            // An open properties window follows the selection.
            if (m_propertiesWindow && m_propertiesWindow->isVisible()) {
                m_propertiesWindow->showFile(listItemPath(item));
            }
            
            // Browsing the tiles does not develop every image passed; the
            // preview is rendered when it is shown.
            if (m_centerView == CenterView::Preview) {
                showLibraryPlaceholder(listItemPath(item));
                if (m_compareMode == CompareMode::JpegSideBySide
                    || m_compareMode == CompareMode::JpegSplit) {
                    requestReferenceJpeg(listItemPath(item),
                                         m_previewRotationCombo->currentData().toInt());
                }
                // A scene that is at hand, kept from before or developed in
                // advance, is shown without the pause that collects changes.
                bool atHand = false;
                if (!m_busy && !m_rendering && m_autoPreviewCheckBox->isChecked()
                    && m_processorMutex.tryLock()) {
                    atHand = m_processor.hasFinishedScene(listItemPath(item), currentSettings());
                    m_processorMutex.unlock();
                }
                if (atHand) {
                    markPresetModified();
                    m_autoPreviewTimer->stop();
                    onUpdatePreview();
                } else {
                    queueAutoPreview();
                }
            }
            updateControls(false);
        }
    });
    connect(m_presetCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onPresetSelected);
    connect(m_savePresetButton, &QPushButton::clicked,
            this, &MainWindow::onSavePresetClicked);
        connect(m_resetPresetButton, &QPushButton::clicked,
            this, &MainWindow::onResetPresetClicked);
    connect(m_statusClearTimer, &QTimer::timeout, m_statusLabel, &QLabel::clear);
    connect(m_autoPreviewTimer, &QTimer::timeout, this, &MainWindow::onAutoPreviewTimer);
    connect(m_exposureScopeTimer,
            &QTimer::timeout,
            this,
            &MainWindow::pushExposureToolsFromCache);
    // The preview is expensive to render, so only queue an auto-preview
    // update once the user has finished dragging the slider. The curve
    // widget and the spinbox still update live via the valueChanged
    // connections below.
    connect(m_rTransitionStartSlider, &QSlider::sliderReleased, this, [this]() {
        queueAutoPreview();
    });
    connect(m_rTransitionDelaySlider, &QSlider::sliderReleased, this, [this]() {
        queueAutoPreview();
    });
    connect(m_rTransitionSmoothnessSlider, &QSlider::sliderReleased, this, [this]() {
        queueAutoPreview();
    });
    connect(m_rLumaNoiseReductionSlider, &QSlider::sliderReleased, this, [this]() {
        queueAutoPreview();
    });
    connect(m_chromaNoiseReductionSlider, &QSlider::sliderReleased, this, [this]() {
        queueAutoPreview();
    });
    connect(m_lumaNoiseReductionSlider, &QSlider::sliderReleased, this, [this]() {
        queueAutoPreview();
    });
    // Keep the visual merge curve in sync with the sliders.
    connect(m_rTransitionStartSlider, &QSlider::valueChanged, this, [this](int) {
        m_transitionCurveWidget->setParameters(
            mergeStartFromSlider(m_rTransitionStartSlider->value()),
            m_rTransitionDelaySlider->value() / 100.0,
            m_rTransitionSmoothnessSlider->value() / 100.0);
    });
    connect(m_rTransitionDelaySlider, &QSlider::valueChanged, this, [this](int) {
        m_transitionCurveWidget->setParameters(
            mergeStartFromSlider(m_rTransitionStartSlider->value()),
            m_rTransitionDelaySlider->value() / 100.0,
            m_rTransitionSmoothnessSlider->value() / 100.0);
    });
    connect(m_rTransitionSmoothnessSlider, &QSlider::valueChanged, this, [this](int) {
        m_transitionCurveWidget->setParameters(
            mergeStartFromSlider(m_rTransitionStartSlider->value()),
            m_rTransitionDelaySlider->value() / 100.0,
            m_rTransitionSmoothnessSlider->value() / 100.0);
    });
    // Prime the curve with the initial slider values.
    m_transitionCurveWidget->setParameters(
        mergeStartFromSlider(m_rTransitionStartSlider->value()),
        m_rTransitionDelaySlider->value() / 100.0,
        m_rTransitionSmoothnessSlider->value() / 100.0);
    connect(m_previewZoomSlider, &QSlider::valueChanged, this, &MainWindow::onPreviewZoomChanged);
    // Keep the exposure tools in sync with the visible part of the preview
    // window whenever the user zooms or scrolls.
    const auto refreshExposureToolsIfVisible = [this]() {
        if (m_exposureToolsWindow->metersVisibleAreaOnly()) {
            pushExposureToolsFromCache();
        }
    };
    connect(m_previewZoomSlider, &QSlider::valueChanged, this,
            [refreshExposureToolsIfVisible](int) { refreshExposureToolsIfVisible(); });
    connect(m_previewScrollArea->horizontalScrollBar(), &QScrollBar::valueChanged,
            this, [refreshExposureToolsIfVisible](int) { refreshExposureToolsIfVisible(); });
    connect(m_previewScrollArea->verticalScrollBar(), &QScrollBar::valueChanged,
            this, [refreshExposureToolsIfVisible](int) { refreshExposureToolsIfVisible(); });
    // The split line is placed relative to the visible area, so scrolling
    // repaints the whole view. The original view follows the edited one.
    const auto onPreviewScrolled = [this](int) {
        if (m_previewLabel->splitCompare()) {
            m_previewLabel->update();
        }
        syncOriginalScrollPosition();
    };
    connect(m_previewScrollArea->horizontalScrollBar(), &QScrollBar::valueChanged,
            this, onPreviewScrolled);
    connect(m_previewScrollArea->verticalScrollBar(), &QScrollBar::valueChanged,
            this, onPreviewScrolled);
    connect(m_originalScrollArea->horizontalScrollBar(), &QScrollBar::valueChanged,
            this, [this](int value) {
                if (!m_syncingScroll) {
                    m_previewScrollArea->horizontalScrollBar()->setValue(value);
                }
            });
    connect(m_originalScrollArea->verticalScrollBar(), &QScrollBar::valueChanged,
            this, [this](int value) {
                if (!m_syncingScroll) {
                    m_previewScrollArea->verticalScrollBar()->setValue(value);
                }
            });
    connect(m_compareCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                setCompareMode(static_cast<CompareMode>(m_compareCombo->itemData(index).toInt()));
            });
    connect(m_whiteBalancePickerButton,
            &QPushButton::toggled,
            this,
            &MainWindow::onWhiteBalancePickerToggled);
    connect(m_previewRotationCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        queueAutoPreview();
    });
    connect(m_removeDefectsCheckBox, &QCheckBox::toggled, this, [this](bool) {
        queueAutoPreview();
    });
    connect(m_markDefectButton, &QPushButton::toggled, this, [this](bool enabled) {
        if (enabled) {
            m_whiteBalancePickerButton->setChecked(false);
            m_previewLabel->setCursor(Qt::CrossCursor);
            showStatus(tr("Click on a dead pixel in the preview."));
        } else {
            m_previewLabel->setCursor(idlePreviewCursor());
        }
    });
    connect(m_learnDefectsButton, &QPushButton::clicked, this, [this]() {
        QStringList paths;
        for (int i = 0; i < m_fileList->count(); ++i) {
            if (!isPassiveItem(m_fileList->item(i))) {
                paths << listItemPath(m_fileList->item(i));
            }
        }
        m_busy = true;
        updateControls(true);
        showStatus(tr("Looking for dead pixels in %1 file(s)...").arg(paths.size()));
        cancelPrefetch();
        QCoreApplication::processEvents();
        QString message;
        bool changed = false;
        {
            const QMutexLocker processorLocker(&m_processorMutex);
            changed = m_processor.learnSensorDefects(paths, message);
        }
        m_busy = false;
        updateControls(false);
        if (changed && hasCurrentPreview()) {
            onUpdatePreview();
        }
        showStatus(message);
    });
    connect(m_clearDefectsButton, &QPushButton::clicked, this, [this]() {
        QListWidgetItem *current = m_fileList->currentItem();
        if (!current) {
            return;
        }
        const QString path = listItemPath(current);
        int count = 0;
        {
            const QMutexLocker processorLocker(&m_processorMutex);
            count = m_processor.sensorDefectCount(path);
        }
        if (QMessageBox::question(this, tr("Clear dead pixel map"),
                                  tr("Remove the saved map of %1 dead pixel(s) for this camera? "
                                     "This cannot be undone.").arg(count))
            != QMessageBox::Yes) {
            return;
        }
        QString message;
        bool cleared = false;
        {
            const QMutexLocker processorLocker(&m_processorMutex);
            cleared = m_processor.clearSensorDefects(path, message);
        }
        if (cleared && hasCurrentPreview()) {
            onUpdatePreview();
        }
        showStatus(message);
    });
    connect(m_correctPreviewOutliersCheckBox,
            &QCheckBox::toggled,
            this,
            [this](bool) {
                m_whiteBalancePickerButton->setChecked(false);
                m_lastPreviewedInputPath.clear();
                updateControls(false);
                queueAutoPreview();
            });
    connect(m_autoPreviewCheckBox, &QCheckBox::toggled, this, [this](bool enabled) {
        if (enabled) {
            queueAutoPreview();
        } else {
            m_autoPreviewTimer->stop();
        }
    });
    connect(m_previewMethodGroup, &QButtonGroup::buttonClicked,
            this, &MainWindow::onPreviewMethodChanged);

    // Bidirectional connections between spinboxes and sliders
    // When slider changes, update spinbox
    connect(m_rTransitionStartSlider, &QSlider::valueChanged, this, [this](int value) {
        m_rTransitionStartSpinBox->setValue(value);
    });
    connect(m_rTransitionDelaySlider, &QSlider::valueChanged, this, [this](int value) {
        m_rTransitionDelaySpinBox->setValue(value);
    });
    connect(m_rTransitionSmoothnessSlider, &QSlider::valueChanged, this, [this](int value) {
        m_rTransitionSmoothnessSpinBox->setValue(value);
    });
    connect(m_rLumaNoiseReductionSlider, &QSlider::valueChanged, this, [this](int value) {
        m_rLumaNoiseReductionSpinBox->setValue(value);
    });
    connect(m_chromaNoiseReductionSlider, &QSlider::valueChanged, this, [this](int value) {
        m_chromaNoiseReductionSpinBox->setValue(value);
    });
    connect(m_lumaNoiseReductionSlider, &QSlider::valueChanged, this, [this](int value) {
        m_lumaNoiseReductionSpinBox->setValue(value);
    });
    connect(m_previewZoomSlider, &QSlider::valueChanged, this, [this](int value) {
        m_previewZoomSpinBox->setValue(value);
    });

    // When spinbox changes, update slider (no auto preview for preview adjustments)
    connect(m_rTransitionStartSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        if (m_rTransitionStartSlider->value() != value) {
            m_rTransitionStartSlider->setValue(value);
            queueAutoPreview();
        }
    });
    connect(m_rTransitionDelaySpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        if (m_rTransitionDelaySlider->value() != value) {
            m_rTransitionDelaySlider->setValue(value);
            queueAutoPreview();
        }
    });
    connect(m_rTransitionSmoothnessSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        if (m_rTransitionSmoothnessSlider->value() != value) {
            m_rTransitionSmoothnessSlider->setValue(value);
            queueAutoPreview();
        }
    });
    connect(m_rLumaNoiseReductionSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        if (m_rLumaNoiseReductionSlider->value() != value) {
            m_rLumaNoiseReductionSlider->setValue(value);
            queueAutoPreview();
        }
    });
    connect(m_chromaNoiseReductionSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        if (m_chromaNoiseReductionSlider->value() != value) {
            m_chromaNoiseReductionSlider->setValue(value);
            queueAutoPreview();
        }
    });
    connect(m_lumaNoiseReductionSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        if (m_lumaNoiseReductionSlider->value() != value) {
            m_lumaNoiseReductionSlider->setValue(value);
            queueAutoPreview();
        }
    });
    connect(m_previewZoomSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        if (m_previewZoomSlider->value() != value) {
            m_previewZoomSlider->setValue(value);
        }
    });

    refreshPresetCombo();
    // Prefer Default when it is present; otherwise start with the first
    // available preset. With no presets at all, retain the factory defaults.
    if (m_presetCombo->count() > 0) {
        loadPreset(m_presetCombo->currentText());
    } else {
        loadPreset(PresetManager::kDefaultPresetName);
    }
    updateControls(false);

    const bool meterVisibleOnly = appSettings().value(
        QStringLiteral("exposureTools/meterVisibleAreaOnly"), false).toBool();
    {
        const QSignalBlocker blocker(
            m_exposureToolsWindow->meterVisibleAreaCheckBox());
        m_exposureToolsWindow->meterVisibleAreaCheckBox()->setChecked(meterVisibleOnly);
    }
    // The toggle checkbox drives whether the exposure tools are shown;
    // applyLayoutMode() honors it. They are populated the first time a
    // preview is rendered (via updatePreviewDisplay).
    const bool exposureToolsVisible = appSettings().value(
        QStringLiteral("exposureTools/visible"), false).toBool();
    {
        const QSignalBlocker blocker(m_showExposureToolsCheckBox);
        m_showExposureToolsCheckBox->setChecked(exposureToolsVisible);
    }
    m_exposureToolsWindow->installEventFilter(this);

    m_leftPanelVisible = appSettings().value(QStringLiteral("ui/leftPanelVisible"), true).toBool();
    m_rightPanelVisible = appSettings().value(QStringLiteral("ui/rightPanelVisible"), true).toBool();
    createViewMenu();
    const bool classicLayout = appSettings().value(QStringLiteral("ui/layoutMode")).toString()
        == QLatin1String("classic");
    applyLayoutMode(classicLayout ? LayoutMode::Classic : LayoutMode::Unified);
    {
        const int tileSize = appSettings().value(QStringLiteral("ui/gridTileSize"), 180).toInt();
        const int tileIndex = std::max(0, m_tileSizeCombo->findData(tileSize));
        const QSignalBlocker blocker(m_tileSizeCombo);
        m_tileSizeCombo->setCurrentIndex(tileIndex);
        setGridTileSize(m_tileSizeCombo->itemData(tileIndex).toInt());
    }
    setCenterView(appSettings().value(QStringLiteral("ui/centerView")).toString()
                          == QLatin1String("grid")
                      ? CenterView::Grid
                      : CenterView::Preview);
    setCompareMode(static_cast<CompareMode>(std::clamp(
        appSettings().value(QStringLiteral("ui/compareMode"), 0).toInt(),
        static_cast<int>(CompareMode::Off), static_cast<int>(CompareMode::JpegSplit))));

    // Once the window is up: open the library, then the folder used last.
    QTimer::singleShot(0, this, &MainWindow::startSession);
}

void MainWindow::createViewMenu()
{
    QMenu *viewMenu = menuBar()->addMenu(tr("&View"));

    QActionGroup *layoutGroup = new QActionGroup(this);
    m_unifiedLayoutAction = viewMenu->addAction(tr("Single Window"));
    m_unifiedLayoutAction->setCheckable(true);
    m_unifiedLayoutAction->setToolTip(
        tr("Folders and images, preview, and settings in one window."));
    layoutGroup->addAction(m_unifiedLayoutAction);
    m_classicLayoutAction = viewMenu->addAction(tr("Separate Windows"));
    m_classicLayoutAction->setCheckable(true);
    m_classicLayoutAction->setToolTip(
        tr("Preview and exposure tools in windows of their own."));
    layoutGroup->addAction(m_classicLayoutAction);
    connect(m_unifiedLayoutAction, &QAction::triggered, this,
            [this]() { applyLayoutMode(LayoutMode::Unified); });
    connect(m_classicLayoutAction, &QAction::triggered, this,
            [this]() { applyLayoutMode(LayoutMode::Classic); });

    viewMenu->addSeparator();
    QMenu *compareMenu = viewMenu->addMenu(tr("Compare"));
    QActionGroup *compareGroup = new QActionGroup(this);
    const auto addCompareAction = [&](const QString &text, CompareMode mode) {
        QAction *action = compareMenu->addAction(text);
        action->setCheckable(true);
        compareGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, mode]() { setCompareMode(mode); });
        return action;
    };
    // In the order of CompareMode.
    m_compareActions = {
        addCompareAction(tr("Off"), CompareMode::Off),
        addCompareAction(tr("Side by Side"), CompareMode::SideBySide),
        addCompareAction(tr("Split Line"), CompareMode::Split),
        addCompareAction(tr("Camera JPEG, Side by Side"), CompareMode::JpegSideBySide),
        addCompareAction(tr("Camera JPEG, Split Line"), CompareMode::JpegSplit)};

    m_leftPanelAction = viewMenu->addAction(tr("Folders and Image List"));
    m_leftPanelAction->setCheckable(true);
    m_leftPanelAction->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Left));
    m_rightPanelAction = viewMenu->addAction(tr("Exposure Tools and Settings"));
    m_rightPanelAction->setCheckable(true);
    m_rightPanelAction->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Right));
    connect(m_leftPanelAction, &QAction::triggered, this,
            [this](bool visible) { setSidePanelsVisible(visible, m_rightPanelVisible); });
    connect(m_rightPanelAction, &QAction::triggered, this,
            [this](bool visible) { setSidePanelsVisible(m_leftPanelVisible, visible); });

    viewMenu->addSeparator();
    QActionGroup *centerGroup = new QActionGroup(this);
    m_previewViewAction = viewMenu->addAction(tr("Preview"));
    m_previewViewAction->setCheckable(true);
    m_previewViewAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_1));
    centerGroup->addAction(m_previewViewAction);
    m_gridViewAction = viewMenu->addAction(tr("Image Grid"));
    m_gridViewAction->setCheckable(true);
    m_gridViewAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_2));
    centerGroup->addAction(m_gridViewAction);
    connect(m_previewViewAction, &QAction::triggered, this,
            [this]() { setCenterView(CenterView::Preview); });
    connect(m_gridViewAction, &QAction::triggered, this,
            [this]() { setCenterView(CenterView::Grid); });

    viewMenu->addSeparator();
    QAction *refreshAction = viewMenu->addAction(tr("Refresh Image List"));
    refreshAction->setShortcut(QKeySequence::Refresh);
    refreshAction->setToolTip(tr("Reads the folder of the image list again."));
    connect(refreshAction, &QAction::triggered, this, [this]() {
        if (m_catalogView) {
            showCatalog();
        } else if (m_searchActive) {
            runSearch(m_searchQuery);
        } else if (!m_listFolder.isEmpty() && !m_busy) {
            loadFolder(m_listFolder);
        }
    });

    viewMenu->addSeparator();
    QAction *exposureToolsAction = viewMenu->addAction(tr("Exposure Tools"));
    exposureToolsAction->setCheckable(true);
    exposureToolsAction->setChecked(m_showExposureToolsCheckBox->isChecked());
    connect(exposureToolsAction, &QAction::toggled,
            m_showExposureToolsCheckBox, &QCheckBox::setChecked);
    connect(m_showExposureToolsCheckBox, &QCheckBox::toggled,
            exposureToolsAction, &QAction::setChecked);

    m_libraryMenu = menuBar()->addMenu(tr("&Library"));
    rebuildLibraryMenu();

    QMenu *toolsMenu = menuBar()->addMenu(tr("&Tools"));
    m_installRawTherapeeProfileAction = toolsMenu->addAction(tr("Install RawTherapee Profile..."));
    connect(m_installRawTherapeeProfileAction, &QAction::triggered,
            this, &MainWindow::installRawTherapeeProfile);
    const QAction *locateAction = toolsMenu->addAction(tr("Locate RawTherapee..."));
    connect(locateAction, &QAction::triggered, this, &MainWindow::locateRawTherapee);
    // RawTherapee may have been installed or removed since the last look.
    connect(toolsMenu, &QMenu::aboutToShow, this, &MainWindow::refreshRawTherapeeAvailability);
    refreshRawTherapeeAvailability();

    QMenu *helpMenu = menuBar()->addMenu(tr("&Help"));
    QAction *manualAction = helpMenu->addAction(tr("Manual"));
    manualAction->setShortcut(QKeySequence::HelpContents);
    connect(manualAction, &QAction::triggered, this, [this]() {
        if (!m_manualWindow) {
            m_manualWindow = new ManualWindow(this);
        }
        m_manualWindow->show();
        m_manualWindow->raise();
        m_manualWindow->activateWindow();
    });
}

void MainWindow::applyLayoutMode(LayoutMode mode)
{
    if (m_layoutApplied) {
        if (mode == m_layoutMode) {
            return;
        }
        saveLayoutState();
    }
    m_layoutMode = mode;
    m_layoutApplied = true;
    const bool unified = mode == LayoutMode::Unified;
    const bool scopesWanted = m_showExposureToolsCheckBox->isChecked();
    QSettings settings = appSettings();

    if (unified) {
        m_previewWindow->hide();
        m_mainSplitter->insertWidget(1, m_previewPanel);
        m_previewPanel->show();
        // Adding the exposure tools to the splitter turns them from a window
        // into a panel above the settings.
        m_rightSplitter->insertWidget(0, m_exposureToolsWindow);
        m_exposureToolsWindow->setMinimumSize(0, 160);
        m_exposureToolsWindow->setVisible(scopesWanted);
    } else {
        m_exposureToolsWindow->setParent(this, Qt::Window);
        m_exposureToolsWindow->setMinimumSize(420, 360);
        const QByteArray exposureGeometry =
            settings.value(QStringLiteral("windows/exposureToolsGeometry")).toByteArray();
        if (!exposureGeometry.isEmpty()) {
            m_exposureToolsWindow->restoreGeometry(exposureGeometry);
        } else {
            m_exposureToolsWindow->resize(620, 460);
        }
        m_previewWindow->layout()->addWidget(m_previewPanel);
        m_previewPanel->show();
        const QByteArray previewGeometry =
            settings.value(QStringLiteral("windows/previewGeometry")).toByteArray();
        if (!previewGeometry.isEmpty()) {
            m_previewWindow->restoreGeometry(previewGeometry);
        }
    }
    // One row of buttons in the wide classic column, two per row in the
    // narrow column of the single-window layout.
    const auto arrangeButtons = [unified](QGridLayout *grid, const QList<QWidget *> &widgets) {
        for (QWidget *widget : widgets) {
            grid->removeWidget(widget);
        }
        const int columns = unified ? 2 : static_cast<int>(widgets.size());
        for (int i = 0; i < widgets.size(); ++i) {
            grid->addWidget(widgets.at(i), i / columns, i % columns);
        }
        // Classic: the buttons keep their size and the rest of the row stays empty.
        // Every column a previous arrangement may have used is set again.
        constexpr int kMaximumColumns = 8;
        for (int column = 0; column < kMaximumColumns; ++column) {
            grid->setColumnStretch(column, unified ? (column < 2 ? 1 : 0)
                                                   : (column == widgets.size() ? 1 : 0));
        }
    };
    // The folder tree fills the list in the single-window layout, so the
    // button for adding files is left out there. Drag and drop still adds files.
    m_fileButtonsLayout->removeWidget(m_fileButtons.first());
    m_fileButtons.first()->setVisible(!unified);
    arrangeButtons(m_fileButtonsLayout, unified ? m_fileButtons.mid(1) : m_fileButtons);
    arrangeButtons(m_convertButtonsLayout, m_convertButtons);
    m_folderPanel->setVisible(unified);
    m_showPreviewButton->setVisible(!unified);
    m_showExposureToolsButton->setVisible(!unified);
    m_showExposureToolsCheckBox->setText(
        unified ? tr("Exposure tools") : tr("Exposure tools window"));
    m_showExposureToolsCheckBox->setToolTip(
        unified ? tr("Show or hide the exposure tools (Histogram, RGB/Luma Waveform) "
                     "above the settings.")
                : tr("Show or hide the floating Exposure Tools window (Histogram, "
                     "RGB/Luma Waveform)."));

    const QByteArray geometry = settings.value(
        unified ? QStringLiteral("windows/unifiedGeometry")
                : QStringLiteral("windows/classicGeometry")).toByteArray();
    if (!geometry.isEmpty()) {
        restoreGeometry(geometry);
    } else {
        if (isMaximized() || isFullScreen()) {
            showNormal();
        }
        if (unified) {
            // Most of the screen, since the preview shares the window.
            const QScreen *windowScreen = screen() ? screen() : QGuiApplication::primaryScreen();
            const QRect available = windowScreen->availableGeometry();
            const QSize size(available.width() * 9 / 10, available.height() * 9 / 10);
            resize(size);
            move(available.center() - QPoint(size.width() / 2, size.height() / 2));
        } else {
            resize(900, 760);
        }
    }

    for (int i = 0; i < m_mainSplitter->count(); ++i) {
        m_mainSplitter->setCollapsible(i, false);
    }
    const int leftIndex = m_mainSplitter->indexOf(m_leftSplitter);
    const int rightIndex = m_mainSplitter->indexOf(m_rightColumn);
    if (unified) {
        m_mainSplitter->setStretchFactor(leftIndex, 0);
        m_mainSplitter->setStretchFactor(m_mainSplitter->indexOf(m_previewPanel), 1);
        m_mainSplitter->setStretchFactor(rightIndex, 0);
        const int total = std::max(width(), 1200);
        m_mainSplitter->setSizes({total * 16 / 100, total * 54 / 100, total * 30 / 100});
        m_rightSplitter->setStretchFactor(0, 0);
        m_rightSplitter->setStretchFactor(1, 1);
        m_rightSplitter->setSizes({260, 740});
        m_leftSplitter->setSizes({450, 550});
        m_mainSplitter->restoreState(
            settings.value(QStringLiteral("ui/unifiedSplitter")).toByteArray());
        m_leftSplitter->restoreState(
            settings.value(QStringLiteral("ui/unifiedLeftSplitter")).toByteArray());
        m_rightSplitter->restoreState(
            settings.value(QStringLiteral("ui/unifiedRightSplitter")).toByteArray());
    } else {
        // The RAF list gets more of the extra width than the controls.
        m_mainSplitter->setStretchFactor(leftIndex, 2);
        m_mainSplitter->setStretchFactor(rightIndex, 1);
        m_mainSplitter->setSizes({460, 460});
        m_previewWindow->show();
        if (scopesWanted) {
            m_exposureToolsWindow->show();
        }
    }

    m_unifiedLayoutAction->setChecked(unified);
    m_classicLayoutAction->setChecked(!unified);
    setSidePanelsVisible(m_leftPanelVisible, m_rightPanelVisible);
    settings.setValue(QStringLiteral("ui/layoutMode"),
                      unified ? QStringLiteral("unified") : QStringLiteral("classic"));
    // The scopes follow the preview once they are visible in their new place.
    if (scopesWanted) {
        pushExposureToolsFromCache();
    }
}

void MainWindow::saveLayoutState()
{
    QSettings settings = appSettings();
    if (m_layoutMode == LayoutMode::Unified) {
        settings.setValue(QStringLiteral("windows/unifiedGeometry"), saveGeometry());
        // With a column put away its width would be saved as nothing.
        if (m_leftPanelVisible && m_rightPanelVisible) {
            settings.setValue(QStringLiteral("ui/unifiedSplitter"), m_mainSplitter->saveState());
        }
        settings.setValue(QStringLiteral("ui/unifiedLeftSplitter"), m_leftSplitter->saveState());
        settings.setValue(QStringLiteral("ui/unifiedRightSplitter"), m_rightSplitter->saveState());
    } else {
        settings.setValue(QStringLiteral("windows/classicGeometry"), saveGeometry());
        settings.setValue(QStringLiteral("windows/previewGeometry"),
                          m_previewWindow->saveGeometry());
        settings.setValue(QStringLiteral("windows/exposureToolsGeometry"),
                          m_exposureToolsWindow->saveGeometry());
    }
}

void MainWindow::setCompareMode(CompareMode mode)
{
    m_compareMode = mode;
    m_splitDragging = false;
    const bool sideBySide =
        mode == CompareMode::SideBySide || mode == CompareMode::JpegSideBySide;
    const bool split = mode == CompareMode::Split || mode == CompareMode::JpegSplit;
    m_originalPane->setVisible(sideBySide);
    m_editedPaneLabel->setVisible(sideBySide);
    m_previewLabel->setSplitCompare(split, superccd::EditParams());
    updateCompareReference();
    if (m_scene) {
        m_previewLabel->setCursor(idlePreviewCursor());
    }
    {
        const QSignalBlocker blocker(m_compareCombo);
        m_compareCombo->setCurrentIndex(m_compareCombo->findData(static_cast<int>(mode)));
    }
    for (int i = 0; i < m_compareActions.size(); ++i) {
        m_compareActions.at(i)->setChecked(i == static_cast<int>(mode));
    }
    appSettings().setValue(QStringLiteral("ui/compareMode"), static_cast<int>(mode));
    if (sideBySide) {
        // The scroll ranges of the original view are only known once it is laid out.
        QTimer::singleShot(0, this, &MainWindow::syncOriginalScrollPosition);
    }
}

void MainWindow::setCenterView(CenterView view)
{
    m_centerView = view;
    const bool grid = view == CenterView::Grid;
    m_centerStack->setCurrentIndex(grid ? 1 : 0);
    m_previewViewButton->setChecked(!grid);
    m_gridViewButton->setChecked(grid);
    // Beside the grid the catalog data of the image is edited, beside the
    // preview its develop settings.
    m_rightColumn->setCurrentWidget(grid ? static_cast<QWidget *>(m_catalogPanel)
                                         : static_cast<QWidget *>(m_rightSplitter));
    updateCatalogPanel();
    m_compareControls->setVisible(!grid);
    m_zoomControls->setVisible(!grid);
    m_gridControls->setVisible(grid);
    m_previewViewAction->setChecked(!grid);
    m_gridViewAction->setChecked(grid);
    appSettings().setValue(QStringLiteral("ui/centerView"),
                           grid ? QStringLiteral("grid") : QStringLiteral("preview"));
    if (grid) {
        m_gridView->scrollTo(m_gridView->currentIndex());
        m_gridView->setFocus();
        if (m_catalogView && m_tileWindowTimer) {
            m_tileWindowTimer->start();
        }
    } else if (isPassiveItem(m_fileList->currentItem())) {
        // Shows what there is to see of a file that is not developed.
        emit m_fileList->currentRowChanged(m_fileList->currentRow());
    } else if (m_fileList->currentItem() && !hasCurrentPreview()) {
        // The image selected among the tiles has not been developed yet.
        showLibraryPlaceholder(listItemPath(m_fileList->currentItem()));
        queueAutoPreview();
    }
}

void MainWindow::fitPreviewToView()
{
    if (!m_scene || m_scene->width <= 0 || m_scene->height <= 0) {
        return;
    }
    // The whole viewport, as it is without scroll bars.
    const QSize available = m_previewScrollArea->maximumViewportSize();
    const double fit = std::min(static_cast<double>(available.width()) / m_scene->width,
                                static_cast<double>(available.height()) / m_scene->height);
    m_previewZoomSlider->setValue(std::clamp(static_cast<int>(std::floor(fit * 100.0)),
                                             m_previewZoomSlider->minimum(),
                                             m_previewZoomSlider->maximum()));
}

void MainWindow::setSidePanelsVisible(bool left, bool right)
{
    m_leftPanelVisible = left;
    m_rightPanelVisible = right;
    // Only the single-window layout has the preview between two columns.
    const bool unified = m_layoutMode == LayoutMode::Unified;
    m_leftSplitter->setVisible(!unified || left);
    m_rightColumn->setVisible(!unified || right);
    m_leftPanelButton->setVisible(unified);
    m_rightPanelButton->setVisible(unified);
    m_leftPanelButton->setChecked(left);
    m_rightPanelButton->setChecked(right);
    m_leftPanelAction->setChecked(left);
    m_rightPanelAction->setChecked(right);
    m_leftPanelAction->setEnabled(unified);
    m_rightPanelAction->setEnabled(unified);
    appSettings().setValue(QStringLiteral("ui/leftPanelVisible"), left);
    appSettings().setValue(QStringLiteral("ui/rightPanelVisible"), right);
}

void MainWindow::setGridTileSize(int size)
{
    m_tileDelegate->setTileSize(size);
    // The view lays its tiles out again for the new size.
    m_gridView->setGridSize(QSize());
    m_gridView->doItemsLayout();
    m_gridView->scrollTo(m_gridView->currentIndex());
    appSettings().setValue(QStringLiteral("ui/gridTileSize"), size);
}

void MainWindow::updateCompareReference()
{
    const bool wantsJpeg = m_compareMode == CompareMode::JpegSideBySide
        || m_compareMode == CompareMode::JpegSplit;
    QImage reference;
    QString label = tr("Original");
    if (wantsJpeg && m_scene && !m_scenePath.isEmpty()) {
        const int rotation = m_previewRotationCombo->currentData().toInt();
        if (m_referenceJpegRaw != m_scenePath || rotation != m_referenceJpegRotation) {
            // What the canvases show stays until the JPEG is loaded, which
            // calls this function again.
            requestReferenceJpeg(m_scenePath, rotation);
            return;
        }
        reference = m_referenceJpeg;
        if (!reference.isNull()) {
            label = m_referenceJpegEmbedded ? tr("Embedded JPEG") : tr("Camera JPEG");
        }
    } else if (!wantsJpeg) {
        m_referenceJpeg = QImage();
        m_referenceJpegRaw.clear();
    }
    m_originalPaneLabel->setText(label);
    m_previewLabel->setReferenceImage(reference, label, false);
    m_originalCanvas->setReferenceImage(reference, label, true);
}

void MainWindow::requestReferenceJpeg(const QString &rawPath, int rotation)
{
    if (rawPath == m_referenceJpegRaw && rotation == m_referenceJpegRotation) {
        return;
    }
    if (m_referenceLoading) {
        if (rawPath != m_referenceLoadingRaw || rotation != m_referenceLoadingRotation) {
            m_referencePendingRaw = rawPath;
            m_referencePendingRotation = rotation;
        } else {
            m_referencePendingRaw.clear();
        }
        return;
    }
    m_referenceLoading = true;
    m_referenceLoadingRaw = rawPath;
    m_referenceLoadingRotation = rotation;
    m_referencePendingRaw.clear();
    QThread *thread = QThread::create([this, rawPath, rotation]() {
        // The camera JPEG has the name of the raw file: DSCF1234.RAF, DSCF1234.JPG.
        // Without one, the small preview JPEG inside the raw file is used.
        const QFileInfo rawInfo(rawPath);
        const QFileInfoList candidates = rawInfo.dir().entryInfoList(
            {rawInfo.completeBaseName() + QStringLiteral(".jpg"),
             rawInfo.completeBaseName() + QStringLiteral(".jpeg")},
            QDir::Files | QDir::Readable);
        const bool embedded = candidates.isEmpty();
        // Loaded as stored and turned like the preview, which keeps both in
        // step when the rotation is changed by hand.
        QImage loaded;
        if (embedded) {
            SuperCCDProcessor::extractEmbeddedThumbnail(rawPath, loaded);
        } else {
            QImageReader reader(candidates.first().absoluteFilePath());
            reader.setAutoTransform(false);
            loaded = reader.read();
        }
        const QImage image = rotatedThumbnail(loaded, rotation);
        QMetaObject::invokeMethod(
            this,
            [this, rawPath, rotation, image, embedded]() {
                onReferenceJpegLoaded(rawPath, rotation, image, embedded);
            },
            Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->setStackSize(kRenderThreadStackBytes);
    m_referenceThread = thread;
    thread->start();
}

void MainWindow::onReferenceJpegLoaded(const QString &rawPath, int rotation, const QImage &image,
                                       bool embedded)
{
    m_referenceLoading = false;
    m_referenceJpeg = image;
    m_referenceJpegRaw = rawPath;
    m_referenceJpegRotation = rotation;
    m_referenceJpegEmbedded = embedded;
    if (!m_referencePendingRaw.isEmpty()) {
        const QString pendingRaw = m_referencePendingRaw;
        requestReferenceJpeg(pendingRaw, m_referencePendingRotation);
    }
    if (rawPath != m_scenePath || !m_scene) {
        return;
    }
    const QString fileName = QFileInfo(rawPath).fileName();
    if (image.isNull()) {
        showStatus(tr("No camera JPEG for %1; comparing with the original instead.").arg(fileName));
    } else if (embedded) {
        showStatus(tr("No camera JPEG next to %1; showing the embedded preview (%2 x %3).")
                       .arg(fileName)
                       .arg(image.width())
                       .arg(image.height()));
    }
    updateCompareReference();
}

void MainWindow::syncOriginalScrollPosition()
{
    if (!m_originalPane->isVisible()) {
        return;
    }
    m_syncingScroll = true;
    m_originalScrollArea->horizontalScrollBar()->setValue(
        m_previewScrollArea->horizontalScrollBar()->value());
    m_originalScrollArea->verticalScrollBar()->setValue(
        m_previewScrollArea->verticalScrollBar()->value());
    m_syncingScroll = false;
}

void MainWindow::showImageContextMenu(const QString &path, const QPoint &globalPosition)
{
    // An image that is no longer in its folder can only leave the library.
    for (int row = 0; row < m_fileList->count(); ++row) {
        QListWidgetItem *item = m_fileList->item(row);
        if (isLockedItem(item) && listItemPath(item) == path) {
            return; // Nothing can be done with a locked file.
        }
        if (!isMissingItem(item) || listItemPath(item) != path) {
            continue;
        }
        QMenu missingMenu(this);
        const QAction *removeAction = missingMenu.addAction(tr("Remove from Catalog"));
        if (missingMenu.exec(globalPosition) == removeAction) {
            const QString key = item->data(kItemLibraryKeyRole).toString();
            m_library.removeByKey(key);
            m_catalog.remove(key);
            scheduleCatalogFlush();
            delete m_fileList->takeItem(row);
            refreshMissingImages();
            if (!m_fileList->currentItem() && m_fileList->count() > 0) {
                m_fileList->setCurrentRow(0);
            }
        }
        return;
    }
    QMenu menu(this);
    const QAction *propertiesAction = menu.addAction(tr("Properties..."));
    QAction *removeSettingsAction = menu.addAction(tr("Remove Develop Settings"));
    removeSettingsAction->setEnabled(m_imageSettingsManager->hasImageSettings(path));
    removeSettingsAction->setToolTip(
        tr("Deletes the sidecar file of the image, which returns it to the Default preset."));
    const QAction *chosen = menu.exec(globalPosition);
    if (chosen == propertiesAction) {
        showImageProperties(path);
    } else if (chosen == removeSettingsAction) {
        removeDevelopSettings(path);
    }
}

void MainWindow::showImageProperties(const QString &path)
{
    if (!m_propertiesWindow) {
        m_propertiesWindow = new ImagePropertiesWindow(this);
    }
    m_propertiesWindow->showFile(path);
    m_propertiesWindow->show();
    m_propertiesWindow->raise();
    m_propertiesWindow->activateWindow();
}

Qt::CursorShape MainWindow::idlePreviewCursor() const
{
    if (m_whiteBalancePickerButton->isChecked() || m_markDefectButton->isChecked()) {
        return Qt::CrossCursor;
    }
    return m_scene ? Qt::OpenHandCursor : Qt::ArrowCursor;
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_previewWindow && event->type() == QEvent::Close) {
        appSettings().setValue(QStringLiteral("windows/previewGeometry"),
                               m_previewWindow->saveGeometry());
    }

    if (watched == m_exposureToolsWindow) {
        if (event->type() == QEvent::Close && m_exposureToolsWindow->isWindow()) {
            appSettings().setValue(QStringLiteral("windows/exposureToolsGeometry"),
                                   m_exposureToolsWindow->saveGeometry());
            appSettings().setValue(
                QStringLiteral("exposureTools/meterVisibleAreaOnly"),
                m_exposureToolsWindow->metersVisibleAreaOnly());
            // Closing the window via the X button is treated as a hide,
            // not a "turn this off permanently" — the toggle checkbox
            // and the `exposureTools/visible` setting keep whatever
            // state the user last chose. Reflect that in the UI: the
            // window is hidden but the checkbox is left alone.
        }
    }

    const bool editedView =
        watched == m_previewLabel || watched == m_previewScrollArea->viewport();
    const bool originalView =
        watched == m_originalCanvas || watched == m_originalScrollArea->viewport();
    if ((editedView || originalView) && m_scene) {
        // The original view only pans and zooms; the picker and the dead
        // pixel marker work on the edited view.
        const bool pickerActive =
            editedView && m_whiteBalancePickerButton->isChecked() && hasCurrentPreview();
        const bool markActive = editedView && m_markDefectButton->isChecked();
        PreviewCanvas *canvas = editedView ? m_previewLabel : m_originalCanvas;
        switch (event->type()) {
        case QEvent::Resize:
            // The split line follows the visible area.
            if (watched == m_previewScrollArea->viewport() && m_previewLabel->splitCompare()) {
                m_previewLabel->update();
            }
            break;
        case QEvent::MouseButtonPress: {
            QMouseEvent *mouseEvent = static_cast<QMouseEvent *>(event);
            if (markActive && mouseEvent->button() == Qt::LeftButton) {
                markDefectAt(previewCanvasPosition(watched, mouseEvent->position()));
                return true;
            }
            if (pickerActive && mouseEvent->button() == Qt::LeftButton) {
                const QPointF canvasPosition =
                    previewCanvasPosition(watched, mouseEvent->position());
                if (m_previewLabel->rect().contains(canvasPosition.toPoint())) {
                    m_previewLabel->setWhiteBalancePickerPosition(canvasPosition);
                    applyWhiteBalancePickerSample();
                }
                return true;
            }
            if (editedView && mouseEvent->button() == Qt::LeftButton
                && m_previewLabel->isNearSplitLine(
                       previewCanvasPosition(watched, mouseEvent->position()))) {
                m_splitDragging = true;
                return true;
            }
            if (mouseEvent->button() == Qt::LeftButton) {
                m_previewDragging = true;
                m_lastPreviewDragPos = mouseEvent->globalPosition().toPoint();
                canvas->setCursor(Qt::ClosedHandCursor);
                return true;
            }
            break;
        }
        case QEvent::MouseButtonDblClick: {
            QMouseEvent *mouseEvent = static_cast<QMouseEvent *>(event);
            if (mouseEvent->button() != Qt::LeftButton) {
                break;
            }
            if (!pickerActive && !markActive) {
                togglePreviewFitZoom(previewCanvasPosition(watched, mouseEvent->position()));
            }
            return true;
        }
        case QEvent::Wheel: {
            QWheelEvent *wheelEvent = static_cast<QWheelEvent *>(event);
            const int delta = wheelEvent->angleDelta().y();
            if (pickerActive) {
                const QPointF canvasPosition =
                    previewCanvasPosition(watched, wheelEvent->position());
                if (m_previewLabel->rect().contains(canvasPosition.toPoint())) {
                    m_previewLabel->setWhiteBalancePickerPosition(canvasPosition);
                    m_previewLabel->resizeWhiteBalancePicker(delta);
                }
                return true;
            }
            if (delta != 0) {
                // In proportion to the movement and to the zoom: one notch of a
                // wheel (120 units) changes the zoom by a fixed share. A trackpad
                // or a smooth wheel sends many small movements, which add up
                // here instead of each counting as a full step.
                m_wheelZoomRemainder += delta / 120.0 * kWheelZoomSharePerNotch
                    * m_previewZoomSlider->value();
                const int step = static_cast<int>(std::trunc(m_wheelZoomRemainder));
                if (step != 0) {
                    m_wheelZoomRemainder -= step;
                    m_previewZoomSlider->setValue(
                        std::clamp(m_previewZoomSlider->value() + step,
                                   m_previewZoomSlider->minimum(),
                                   m_previewZoomSlider->maximum()));
                }
                return true;
            }
            break;
        }
        case QEvent::MouseMove: {
            if (pickerActive) {
                QMouseEvent *mouseEvent = static_cast<QMouseEvent *>(event);
                const QPointF canvasPosition =
                    previewCanvasPosition(watched, mouseEvent->position());
                if (m_previewLabel->rect().contains(canvasPosition.toPoint())) {
                    m_previewLabel->setWhiteBalancePickerPosition(canvasPosition);
                } else {
                    m_previewLabel->hideWhiteBalancePicker();
                }
                return true;
            }
            QMouseEvent *mouseEvent = static_cast<QMouseEvent *>(event);
            if (m_splitDragging) {
                m_previewLabel->setSplitFromCanvasX(
                    previewCanvasPosition(watched, mouseEvent->position()).x());
                return true;
            }
            if (!m_previewDragging) {
                if (watched == m_previewLabel && m_previewLabel->splitCompare() && !markActive) {
                    m_previewLabel->setCursor(
                        m_previewLabel->isNearSplitLine(mouseEvent->position())
                            ? Qt::SplitHCursor
                            : idlePreviewCursor());
                }
                break;
            }
            const QPoint currentPos = mouseEvent->globalPosition().toPoint();
            const QPoint delta = currentPos - m_lastPreviewDragPos;
            m_lastPreviewDragPos = currentPos;
            m_previewScrollArea->horizontalScrollBar()->setValue(m_previewScrollArea->horizontalScrollBar()->value() - delta.x());
            m_previewScrollArea->verticalScrollBar()->setValue(m_previewScrollArea->verticalScrollBar()->value() - delta.y());
            return true;
        }
        case QEvent::MouseButtonRelease: {
            QMouseEvent *mouseEvent = static_cast<QMouseEvent *>(event);
            if (mouseEvent->button() == Qt::LeftButton && m_splitDragging) {
                m_splitDragging = false;
                return true;
            }
            if (mouseEvent->button() == Qt::LeftButton && m_previewDragging) {
                m_previewDragging = false;
                canvas->setCursor(editedView ? idlePreviewCursor() : Qt::OpenHandCursor);
                return true;
            }
            break;
        }
        case QEvent::Leave:
            if (pickerActive) {
                m_previewLabel->hideWhiteBalancePicker();
                break;
            }
            if (!m_previewDragging && editedView) {
                m_previewLabel->unsetCursor();
            }
            break;
        default:
            break;
        }
    }

    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    saveLayoutState();
    appSettings().setValue(QStringLiteral("exposureTools/visible"),
                           m_showExposureToolsCheckBox->isChecked());
    appSettings().setValue(
        QStringLiteral("exposureTools/meterVisibleAreaOnly"),
        m_exposureToolsWindow->metersVisibleAreaOnly());
    cancelListLoad();
    storeDevelopedPreview();
    m_catalog.flush();
    waitForRender();
    if (m_layoutMode == LayoutMode::Classic) {
        m_previewWindow->close();
        m_exposureToolsWindow->close();
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        // Accept if at least one URL is a RAF file
        for (const QUrl &url : event->mimeData()->urls()) {
            if (url.isLocalFile()) {
                const QString file = url.toLocalFile();
                if (isSupportedInputFile(file)) {
                    event->acceptProposedAction();
                    return;
                }
            }
        }
    }
    event->ignore();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    if (!event->mimeData()->hasUrls()) {
        event->ignore();
        return;
    }

    QStringList newFiles;
    for (const QUrl &url : event->mimeData()->urls()) {
        if (!url.isLocalFile())
            continue;
        const QString file = url.toLocalFile();
        if (!isSupportedInputFile(file))
            continue;

        // Check if already in list
        bool exists = false;
        for (int i = 0; i < m_fileList->count(); ++i) {
            if (listItemPath(m_fileList->item(i)) == file) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            newFiles.append(file);
        }
    }

    if (!newFiles.isEmpty()) {
        for (const QString &file : newFiles) {
            addFileToList(file);
        }

        if (!m_fileList->currentItem() && m_fileList->count() > 0) {
            m_fileList->setCurrentRow(m_fileList->count() - 1);
        }
        showStatus(tr("Added %1 file(s) by drag and drop.").arg(newFiles.size()));
        updateControls(m_busy);
    }

    event->acceptProposedAction();
}

void MainWindow::onAddFiles()
{
    QStringList files = QFileDialog::getOpenFileNames(this,
                                                      tr("Select Fujifilm RAF files"),
                                                      QString(),
                                                      tr("Fujifilm raw files (*.raf *.raw *.am);;RAF files (*.raf);;"
                                                         "F200EXR RAW files (*.raw *.am);;All files (*)"));
    if (files.isEmpty())
        return;

    for (const QString &file : files) {
        addFileToList(file);
    }

    if (!m_fileList->currentItem() && m_fileList->count() > 0) {
        m_fileList->setCurrentRow(m_fileList->count() - 1);
    }
    updateControls(m_busy);
}

PreviewLibrary::Entry MainWindow::listEntryForFile(const QString &file, QString *problems)
{
    PreviewLibrary::Entry entry;
    if (m_library.isOpen() && m_library.load(file, entry)) {
        return entry;
    }

    entry = readListEntryFromRaw(file, problems);
    if (m_library.isOpen()) {
        m_library.save(file, entry);
    }
    return entry;
}

bool MainWindow::addFileToList(const QString &file, const PreviewLibrary::Entry *loaded,
                               const QString &loadProblems)
{
    for (int i = 0; i < m_fileList->count(); ++i) {
        if (listItemPath(m_fileList->item(i)) == file) {
            if (!isMissingItem(m_fileList->item(i))) {
                return false;
            }
            // The file is back: its entry as a missing image goes.
            delete m_fileList->takeItem(i);
            break;
        }
    }
    const QFileInfo info(file);
    auto *item = new QListWidgetItem(QString(), m_fileList);
    item->setData(Qt::UserRole, file);
    item->setSizeHint(QSize(0, 72));
    QString problems = loadProblems;
    const PreviewLibrary::Entry entry = loaded ? *loaded : listEntryForFile(file, &problems);
    item->setToolTip(file + problems);
    item->setData(kItemPreviewRotationRole, entry.rotation);
    item->setData(kItemIsF200RawRole, entry.isF200Dump);
    m_fileList->setItemWidget(item,
                              createFileListRow(info.fileName(),
                                                file,
                                                entry.preview,
                                                entry.metadata,
                                                m_fileList));
    setItemThumbnail(item, entry.preview);
    updateDevelopBadge(item);
    // Every image listed is in the catalog from then on.
    if (m_catalog.isOpen()) {
        const QString key = PreviewLibrary::imageKey(file);
        m_catalog.noteImage(file, key, entry.metadata);
        item->setData(kItemLibraryKeyRole, key);
        applyCatalogRecord(item);
        scheduleCatalogFlush();
    }
    return true;
}

void MainWindow::applyCatalogRecord(QListWidgetItem *item)
{
    const ImageCatalog::Record *record =
        m_catalog.find(item->data(kItemLibraryKeyRole).toString());
    item->setData(kItemRatingRole, record ? record->rating : 0);
    item->setData(kItemLabelRole, record ? record->label : QString());
    if (item == m_fileList->currentItem()) {
        updateCatalogPanel();
    }
}

void MainWindow::updateCatalogPanel()
{
    // The selected images, or the current one when nothing is selected.
    QList<QListWidgetItem *> items = m_fileList->selectedItems();
    if (items.isEmpty() && m_fileList->currentItem()) {
        items.append(m_fileList->currentItem());
    }
    QList<ImageCatalog::Record> records;
    int missing = 0;
    for (const QListWidgetItem *item : std::as_const(items)) {
        if (const ImageCatalog::Record *record =
                m_catalog.find(item->data(kItemLibraryKeyRole).toString())) {
            records.append(*record);
            missing += isMissingItem(item) ? 1 : 0;
        }
    }
    m_catalogPanel->setRecords(records, missing);
}

void MainWindow::scheduleCatalogFlush()
{
    m_catalogFlushTimer->start();
}

QListWidgetItem *MainWindow::addMissingImageToList(const ImageCatalog::Record &record)
{
    auto *item = new QListWidgetItem(QString(), m_fileList);
    item->setData(Qt::UserRole, record.path());
    item->setData(kItemMissingRole, true);
    item->setData(kItemLibraryKeyRole, record.key);
    item->setData(kItemIsF200RawRole, false);
    item->setData(kItemRatingRole, record.rating);
    item->setData(kItemLabelRole, record.label);
    item->setToolTip(
        PreviewLibrary::isOnConnectedVolume(record.path())
            ? tr("%1 is no longer in its folder. It is still in the catalog.").arg(record.fileName)
            : tr("%1 is on a volume that is not connected.").arg(record.fileName));
    PreviewLibrary::Entry entry;
    if (m_library.loadByKey(record.key, entry)) {
        setItemThumbnail(item, entry.preview);
    }
    // Shown in the grid only: the list on the left holds the files at hand.
    m_fileList->setRowHidden(m_fileList->row(item), true);
    return item;
}

void MainWindow::runSearch(const QString &query)
{
    if (query.trimmed().isEmpty()) {
        return;
    }
    if (!m_catalog.isOpen()) {
        showStatus(tr("Open a library to search its catalog."));
        return;
    }
    if (m_busy) {
        return;
    }
    bool truncated = false;
    const QList<ImageCatalog::Record> found =
        m_catalog.search(query, kMaximumSearchResults, &truncated);

    // The list shows the results instead of a folder.
    cancelListLoad();
    m_fileList->clear();
    clearPreviewForEmptyList();
    if (!m_folderWatcher->directories().isEmpty()) {
        m_folderWatcher->removePaths(m_folderWatcher->directories());
    }
    m_listFolder.clear();
    m_knownFolderFiles.clear();
    m_arrivingFileSizes.clear();
    m_searchActive = true;
    m_catalogView = false;
    m_searchQuery = query;
    m_searchMissing.clear();
    m_pendingFolderFiles.clear();
    for (const ImageCatalog::Record &record : found) {
        if (QFileInfo::exists(record.path())) {
            m_pendingFolderFiles.append(record.path());
        } else {
            m_searchMissing.append(record);
        }
    }
    showStatus(truncated
                   ? tr("More than %1 images match; showing the first %1.").arg(found.size())
                   : tr("%1 image(s) match.").arg(found.size()));
    setCenterView(CenterView::Grid);
    startListLoad(m_pendingFolderFiles);
}

void MainWindow::showCatalog()
{
    if (!m_catalog.isOpen()) {
        showStatus(tr("Open a library to look at its catalog."));
        return;
    }
    if (m_busy) {
        return;
    }
    // The list shows the catalog instead of a folder, like a search result.
    cancelListLoad();
    const int generation = m_listGeneration.load();
    m_fileList->clear();
    clearPreviewForEmptyList();
    if (!m_folderWatcher->directories().isEmpty()) {
        m_folderWatcher->removePaths(m_folderWatcher->directories());
    }
    m_listFolder.clear();
    m_knownFolderFiles.clear();
    m_arrivingFileSizes.clear();
    m_pendingFolderFiles.clear();
    m_searchMissing.clear();
    m_searchActive = true;
    m_catalogView = true;
    m_searchQuery.clear();
    {
        const QSignalBlocker blocker(m_searchEdit);
        m_searchEdit->clear();
        m_catalogPanel->resetSearch();
    }
    setCenterView(CenterView::Grid);
    showStatus(tr("Reading the catalog..."));

    QList<ImageCatalog::Record> records = m_catalog.allImages();
    QThread *thread = QThread::create([this, generation, records]() mutable {
        std::sort(records.begin(), records.end(),
                  [](const ImageCatalog::Record &a, const ImageCatalog::Record &b) {
                      return a.dateTaken != b.dateTaken ? a.dateTaken < b.dateTaken
                                                        : a.fileName < b.fileName;
                  });
        // One look into each folder tells which of its images are there.
        QHash<QString, QSet<QString>> filesInFolder;
        QList<bool> withinReach;
        withinReach.reserve(records.size());
        for (const ImageCatalog::Record &record : std::as_const(records)) {
            if (m_listGeneration.load() != generation) {
                return;
            }
            auto found = filesInFolder.find(record.folder);
            if (found == filesInFolder.end()) {
                QSet<QString> names;
                if (PreviewLibrary::isOnConnectedVolume(record.folder)) {
                    const QStringList entries = QDir(record.folder).entryList(QDir::Files);
                    names = QSet<QString>(entries.cbegin(), entries.cend());
                }
                found = filesInFolder.insert(record.folder, names);
            }
            withinReach.append(found->contains(record.fileName));
        }
        QMetaObject::invokeMethod(
            this,
            [this, generation, records, withinReach]() {
                populateCatalogView(generation, records, withinReach);
            },
            Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    m_catalogThread = thread;
    thread->start();
}

void MainWindow::populateCatalogView(int generation, const QList<ImageCatalog::Record> &records,
                                     const QList<bool> &withinReach)
{
    if (generation != m_listGeneration.load() || !m_catalogView) {
        return;
    }
    QSet<QString> folders;
    int outOfReach = 0;
    m_fileList->setUpdatesEnabled(false);
    m_gridView->setUpdatesEnabled(false);
    for (qsizetype i = 0; i < records.size(); ++i) {
        const ImageCatalog::Record &record = records.at(i);
        const QString path = record.path();
        const bool reachable = withinReach.at(i);
        folders.insert(record.folder);
        outOfReach += reachable ? 0 : 1;
        auto *item = new QListWidgetItem(QString(), m_fileList);
        item->setData(Qt::UserRole, path);
        item->setData(kItemMissingRole, !reachable);
        item->setData(kItemLibraryKeyRole, record.key);
        item->setData(kItemIsF200RawRole, reachable && SuperCCDProcessor::isF200ExrRaw(path));
        item->setData(kItemRatingRole, record.rating);
        item->setData(kItemLabelRole, record.label);
        item->setToolTip(reachable ? path
                         : PreviewLibrary::isOnConnectedVolume(path)
                             ? tr("%1 is no longer in its folder. It is still in the catalog.")
                                   .arg(path)
                             : tr("%1 is on a volume that is not connected.").arg(path));
        if (reachable) {
            updateDevelopBadge(item);
        }
        // The catalog is looked at in the grid: the list on the left holds
        // the images of a folder or of a search.
        m_fileList->setRowHidden(m_fileList->row(item), true);
    }
    m_fileList->setUpdatesEnabled(true);
    m_gridView->setUpdatesEnabled(true);
    // Stays, unlike other status texts: it is what the view is for.
    m_statusClearTimer->stop();
    m_statusLabel->setText(
        outOfReach > 0
            ? tr("Catalog: %1 image(s) in %2 folder(s); %3 of them not within reach.")
                  .arg(records.size()).arg(folders.size()).arg(outOfReach)
            : tr("Catalog: %1 image(s) in %2 folder(s).").arg(records.size()).arg(folders.size()));
    updateControls(m_busy);
    m_tileWindowTimer->start();
}

void MainWindow::updateTileWindow()
{
    if (!m_catalogView || m_centerView != CenterView::Grid) {
        return;
    }
    const int count = m_fileList->count();
    if (count == 0) {
        return;
    }
    // The tiles lie in rows in the order of the list, so the first and the
    // last visible one are found by halving.
    const QAbstractItemModel *model = m_gridView->model();
    const int viewHeight = m_gridView->viewport()->height();
    const auto firstRowWhere = [count](const auto &test) {
        int low = 0;
        int high = count;
        while (low < high) {
            const int middle = (low + high) / 2;
            if (test(middle)) {
                high = middle;
            } else {
                low = middle + 1;
            }
        }
        return low;
    };
    const int firstVisible = firstRowWhere([this, model](int row) {
        return m_gridView->visualRect(model->index(row, 0)).bottom() >= 0;
    });
    const int afterVisible = firstRowWhere([this, model, viewHeight](int row) {
        return m_gridView->visualRect(model->index(row, 0)).top() > viewHeight;
    });
    const int loadFrom = std::max(0, firstVisible - kTileLoadMargin);
    const int loadTo = std::min(count, afterVisible + kTileLoadMargin);
    const int keepFrom = std::max(0, firstVisible - kTileKeepMargin);
    const int keepTo = std::min(count, afterVisible + kTileKeepMargin);

    for (int row = 0; row < count; ++row) {
        if (row == keepFrom) {
            row = keepTo;
            if (row >= count) {
                break;
            }
        }
        QListWidgetItem *item = m_fileList->item(row);
        if (item->data(kItemThumbnailRole).isValid()) {
            item->setData(kItemThumbnailRole, QVariant());
            item->setData(kItemTileTriedRole, QVariant());
        }
    }

    if (m_tilesLoading) {
        // The running batch comes back here when it is done.
        return;
    }
    struct Request {
        int row;
        QString key;
        QString path; // Empty for an image that is not within reach
    };
    QList<Request> requests;
    // The visible tiles first, then those around them.
    const auto collect = [this, &requests](int from, int to) {
        for (int row = from; row < to && requests.size() < kTileLoadBatch; ++row) {
            const QListWidgetItem *item = m_fileList->item(row);
            if (item->data(kItemThumbnailRole).isValid() || item->data(kItemTileTriedRole).toBool()) {
                continue;
            }
            requests.append({row, item->data(kItemLibraryKeyRole).toString(),
                             isMissingItem(item) ? QString() : listItemPath(item)});
        }
    };
    collect(firstVisible, std::min(count, afterVisible));
    collect(std::min(count, afterVisible), loadTo);
    collect(loadFrom, firstVisible);
    if (requests.isEmpty() || !m_library.isOpen()) {
        return;
    }
    m_tilesLoading = true;
    const int generation = m_listGeneration.load();
    // The worker works on its own handle of the library, which is only a path.
    const PreviewLibrary library = m_library;
    QThread *thread = QThread::create([this, generation, library, requests]() {
        for (const Request &request : requests) {
            if (m_listGeneration.load() != generation) {
                break;
            }
            // An image at hand shows its developed state, as in its folder.
            PreviewLibrary::Entry entry;
            const bool found = (!request.path.isEmpty() && library.load(request.path, entry))
                || library.loadByKey(request.key, entry);
            const QImage thumbnail = found && !entry.preview.isNull()
                ? entry.preview.scaled(kTileThumbnailSize, kTileThumbnailSize,
                                       Qt::KeepAspectRatio, Qt::SmoothTransformation)
                : QImage();
            const int rotation = entry.rotation;
            QMetaObject::invokeMethod(
                this,
                [this, generation, request, thumbnail, rotation, found]() {
                    onTileLoaded(generation, request.row, request.key, thumbnail, rotation, found);
                },
                Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(
            this,
            [this]() {
                m_tilesLoading = false;
                m_tileWindowTimer->start();
            },
            Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    m_tileThread = thread;
    thread->start();
}

void MainWindow::onTileLoaded(int generation, int row, const QString &key,
                              const QImage &thumbnail, int rotation, bool found)
{
    if (generation != m_listGeneration.load() || !m_catalogView) {
        return;
    }
    QListWidgetItem *item = m_fileList->item(row);
    // The rows may have moved, when an image was removed from the catalog.
    if (!item || item->data(kItemLibraryKeyRole).toString() != key) {
        return;
    }
    // A tile without a picture in the library is not asked for again.
    item->setData(kItemTileTriedRole, true);
    if (found) {
        item->setData(kItemPreviewRotationRole, rotation);
    }
    if (!thumbnail.isNull()) {
        item->setData(kItemThumbnailRole, QPixmap::fromImage(thumbnail));
    }
}

void MainWindow::endSearch()
{
    m_searchActive = false;
    m_catalogView = false;
    m_searchMissing.clear();
    const QString folder = appSettings().value(QStringLiteral("ui/lastFolder")).toString();
    if (!folder.isEmpty() && !m_busy) {
        loadFolder(folder);
    }
}

void MainWindow::catalogFolderTree()
{
    if (!m_library.isOpen() || !m_catalog.isOpen()) {
        return;
    }
    const QString root = QFileDialog::getExistingDirectory(
        this, tr("Choose the folder to add to the catalog, with its subfolders"),
        m_listFolder.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)
                               : m_listFolder);
    if (root.isEmpty()) {
        return;
    }

    QProgressDialog progress(tr("Looking for images..."), tr("Cancel"), 0, 0, this);
    progress.setWindowTitle(tr("Add Folder to Catalog"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setMinimumWidth(width() * 30 / 100);

    // Reading thumbnail and shooting data of every new image takes a while,
    // so that part runs on a worker thread. What it finds is stored here, on
    // this thread, which owns the library and the catalog.
    const QSet<QString> known = m_catalog.allKeys();
    std::atomic<int> done{0};
    std::atomic<int> total{0};
    std::atomic<bool> cancel{false};
    int added = 0;
    int knownCount = 0;
    QThread *thread = QThread::create([&, root, known]() {
        QStringList files;
        QDirIterator iterator(root, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
        while (iterator.hasNext() && !cancel.load()) {
            const QString file = iterator.next();
            if (isSupportedInputFile(file)) {
                files.append(file);
            }
        }
        total = static_cast<int>(files.size());
        for (const QString &file : std::as_const(files)) {
            if (cancel.load()) {
                break;
            }
            const QString key = PreviewLibrary::imageKey(file);
            PreviewLibrary::Entry entry;
            const bool isKnown = known.contains(key);
            if (!isKnown) {
                entry = readListEntryFromRaw(file, nullptr);
            }
            QMetaObject::invokeMethod(
                this,
                [this, file, key, entry, isKnown, &added, &knownCount]() {
                    if (isKnown) {
                        ++knownCount;
                    } else {
                        m_library.save(file, entry);
                        ++added;
                    }
                    // For a known image this only notes where it lies now.
                    m_catalog.noteImage(file, key, entry.metadata);
                },
                Qt::QueuedConnection);
            ++done;
        }
    });
    thread->setStackSize(kRenderThreadStackBytes);
    QEventLoop loop;
    connect(thread, &QThread::finished, &loop, &QEventLoop::quit);
    QTimer refresh;
    connect(&refresh, &QTimer::timeout, &progress, [&]() {
        if (total.load() > 0) {
            progress.setLabelText(tr("%1 of %2 images are being added to the catalog...")
                                      .arg(done.load())
                                      .arg(total.load()));
            progress.setMaximum(total.load());
            progress.setValue(done.load());
        }
    });
    connect(&progress, &QProgressDialog::canceled, &loop, [&]() { cancel = true; });
    refresh.start(100);
    thread->start();
    loop.exec();
    refresh.stop();
    thread->wait();
    delete thread;
    // What the worker posted last is stored before the count is shown.
    QCoreApplication::processEvents();
    progress.reset();
    m_catalog.flush();
    refreshCatalogChoices();

    QMessageBox::information(
        this, tr("Add Folder to Catalog"),
        tr("%1 image(s) added to the catalog, %2 were in it already.%3")
            .arg(added)
            .arg(knownCount)
            .arg(cancel.load() ? tr("\n\nThe run was cancelled before it was complete.")
                               : QString()));
}

void MainWindow::refreshMissingImages()
{
    // Search results bring their own missing images.
    if (m_searchActive) {
        return;
    }
    for (int row = m_fileList->count() - 1; row >= 0; --row) {
        if (isMissingItem(m_fileList->item(row))) {
            delete m_fileList->takeItem(row);
        }
    }
    if (!m_catalog.isOpen() || m_listFolder.isEmpty()) {
        return;
    }
    // What the catalog knows in this folder and is not among its files now.
    const QList<ImageCatalog::Record> known = m_catalog.imagesInFolder(m_listFolder);
    for (const ImageCatalog::Record &record : known) {
        if (!m_knownFolderFiles.contains(record.path())) {
            addMissingImageToList(record);
        }
    }
}

QStringList MainWindow::otherFilesInFolder(const QString &folder) const
{
    QStringList files;
    const QFileInfoList entries =
        QDir(folder).entryInfoList(QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &entry : entries) {
        // Not the raw files, and not the notes kept beside them.
        const QString suffix = entry.suffix().toLower();
        if (suffix == QLatin1String("superccd") || suffix == QLatin1String("xmp")
            || isSupportedInputFile(entry.absoluteFilePath())) {
            continue;
        }
        files.append(entry.absoluteFilePath());
    }
    return files;
}

void MainWindow::refreshOtherFiles()
{
    const bool wanted =
        m_otherFilesCheckBox->isChecked() && !m_searchActive && !m_listFolder.isEmpty();
    const QStringList files = wanted ? otherFilesInFolder(m_listFolder) : QStringList();
    if (files == m_otherFilesShown) {
        return;
    }
    m_otherFilesShown = files;
    for (int row = m_fileList->count() - 1; row >= 0; --row) {
        if (isLockedItem(m_fileList->item(row))) {
            delete m_fileList->takeItem(row);
        }
    }
    if (files.isEmpty()) {
        return;
    }
    QFileIconProvider icons;
    for (const QString &file : files) {
        auto *item = new QListWidgetItem(QString(), m_fileList);
        item->setData(Qt::UserRole, file);
        item->setData(kItemLockedRole, true);
        item->setData(kItemIsF200RawRole, false);
        item->setToolTip(tr("%1 is not a raw file. It can be looked at, but not worked on.")
                             .arg(QFileInfo(file).fileName()));
        // Until the picture is read, and for files that are no pictures.
        item->setData(kItemThumbnailRole, icons.icon(QFileInfo(file)).pixmap(128, 128));
        // Shown in the grid only: the list on the left holds the raw files.
        m_fileList->setRowHidden(m_fileList->row(item), true);
    }

    // The pictures among them are read on a worker thread, reduced while
    // they are decoded.
    const int generation = m_listGeneration.load();
    QThread *thread = QThread::create([this, files, generation]() {
        for (const QString &file : files) {
            if (m_listGeneration.load() != generation) {
                return;
            }
            QImageReader reader(file);
            reader.setAutoTransform(true);
            const QSize size = reader.size();
            if (!size.isValid()) {
                continue;
            }
            reader.setScaledSize(
                size.scaled(kTileThumbnailSize, kTileThumbnailSize, Qt::KeepAspectRatio));
            const QImage thumbnail = reader.read();
            if (thumbnail.isNull()) {
                continue;
            }
            QMetaObject::invokeMethod(
                this,
                [this, generation, file, thumbnail]() {
                    if (generation != m_listGeneration.load()) {
                        return;
                    }
                    for (int row = 0; row < m_fileList->count(); ++row) {
                        QListWidgetItem *item = m_fileList->item(row);
                        if (isLockedItem(item) && listItemPath(item) == file) {
                            item->setData(kItemThumbnailRole, QPixmap::fromImage(thumbnail));
                        }
                    }
                },
                Qt::QueuedConnection);
        }
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    m_otherFilesThread = thread;
    thread->start();
}

void MainWindow::checkLibrary()
{
    if (!m_library.isOpen()) {
        return;
    }
    if (QMessageBox::question(
            this, tr("Check and Clean Up Library"),
            tr("This removes the previews and the catalog records, with their keywords and "
               "ratings, of images that are no longer where the library knows them. Images "
               "on a volume that is not connected are left alone.\n\nContinue?"))
        != QMessageBox::Yes) {
        return;
    }
    const QString folder = m_library.folder();
    QProgressDialog progress(tr("Checking the library..."), tr("Cancel"), 0, 0, this);
    progress.setWindowTitle(tr("Check and Clean Up Library"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    // Sized relative to the window, as every dialog.
    progress.setMinimumWidth(width() * 30 / 100);

    // The check reads every entry and looks at every image, which takes a
    // while on a network volume, so it runs on a worker thread.
    std::atomic<int> done{0};
    std::atomic<int> total{0};
    std::atomic<bool> cancel{false};
    PreviewLibrary::CheckReport report;
    QThread *thread = QThread::create([&]() {
        report = PreviewLibrary::checkAndClean(folder, [&](int doneNow, int totalNow) {
            done = doneNow;
            total = totalNow;
            return !cancel.load();
        });
    });
    QEventLoop loop;
    connect(thread, &QThread::finished, &loop, &QEventLoop::quit);
    QTimer refresh;
    connect(&refresh, &QTimer::timeout, &progress, [&]() {
        progress.setMaximum(total.load());
        progress.setValue(done.load());
    });
    connect(&progress, &QProgressDialog::canceled, &loop, [&]() { cancel = true; });
    refresh.start(100);
    thread->start();
    loop.exec();
    refresh.stop();
    thread->wait();
    delete thread;
    progress.reset();

    // The catalog: records of images that are gone.
    int catalogRemoved = 0;
    if (!report.cancelled) {
        const QList<ImageCatalog::Record> records = m_catalog.allImages();
        for (const ImageCatalog::Record &record : records) {
            if (!QFileInfo::exists(record.path())
                && PreviewLibrary::isOnConnectedVolume(record.path())) {
                m_catalog.remove(record.key);
                ++catalogRemoved;
            }
        }
        m_catalog.flush();
        refreshCatalogChoices();
    }

    QString summary = tr("%1 entries checked.\n\nRemoved:\n"
                         "- %2 whose image is gone\n"
                         "- %3 whose image or develop settings have changed\n"
                         "- %4 incomplete or unreadable")
                          .arg(report.checked)
                          .arg(report.removedMissing)
                          .arg(report.removedOutdated)
                          .arg(report.removedBroken);
    summary += tr("\n\n%1 catalog record(s) of images that are gone were removed.")
                   .arg(catalogRemoved);
    if (report.skippedOffline > 0) {
        summary += tr("\n\n%1 entries belong to images on a volume that is not connected. "
                      "They were left alone.").arg(report.skippedOffline);
    }
    if (report.cancelled) {
        summary += tr("\n\nThe check was cancelled before it was complete.");
    }
    QMessageBox::information(this, tr("Check and Clean Up Library"), summary);
    m_snapshotPath.clear();
    if (!m_listFolder.isEmpty() && !m_busy) {
        loadFolder(m_listFolder);
    }
}

void MainWindow::setItemThumbnail(QListWidgetItem *item, const QImage &thumbnail)
{
    if (!item || thumbnail.isNull()) {
        return;
    }
    item->setData(kItemThumbnailRole,
                  QPixmap::fromImage(thumbnail.scaled(kTileThumbnailSize, kTileThumbnailSize,
                                                      Qt::KeepAspectRatio,
                                                      Qt::SmoothTransformation)));
    QWidget *row = m_fileList->itemWidget(item);
    if (QLabel *label = row ? row->findChild<QLabel *>(QStringLiteral("thumbLabel")) : nullptr) {
        label->setPixmap(QPixmap::fromImage(
            thumbnail.scaled(label->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    }
}

void MainWindow::storeDevelopedPreview()
{
    // Only for an image whose scene and settings are the ones shown.
    if (!m_library.isOpen() || !m_scene || m_scenePath.isEmpty()
        || m_scenePath != m_savedImageStatePath || m_scenePath != m_lastPreviewedInputPath) {
        return;
    }
    const QFileInfo sidecar(ImageSettingsManager::sidecarPath(m_scenePath));
    if (!sidecar.exists()) {
        return;
    }
    const qint64 stamp = sidecar.lastModified().toMSecsSinceEpoch();
    if (m_snapshotPath == m_scenePath && m_snapshotStamp == stamp) {
        return;
    }

    // The camera preview and the list data are in the library already,
    // unless the library was opened after the image was listed.
    listEntryForFile(m_scenePath, nullptr);
    const QSize size = QSize(m_scene->width, m_scene->height)
                           .scaled(PreviewLibrary::kPreviewSize, PreviewLibrary::kPreviewSize,
                                   Qt::KeepAspectRatio);
    const QImage snapshot = PreviewImageProcessing::renderRegion8(
        *m_scene, currentEditParams(), QRectF(0, 0, m_scene->width, m_scene->height), size);
    if (snapshot.isNull() || !m_library.saveDeveloped(m_scenePath, snapshot)) {
        return;
    }
    m_snapshotPath = m_scenePath;
    m_snapshotStamp = stamp;
    for (int row = 0; row < m_fileList->count(); ++row) {
        if (listItemPath(m_fileList->item(row)) == m_scenePath) {
            setItemThumbnail(m_fileList->item(row), snapshot);
        }
    }
}

void MainWindow::showLibraryPlaceholder(const QString &path)
{
    if (path == m_scenePath && !m_previewLabel->hasPlaceholder()) {
        return;
    }
    PreviewLibrary::Entry entry;
    if (!m_library.isOpen() || !m_library.load(path, entry)) {
        return;
    }
    // Without a scene the canvas has no size of its own yet.
    if (!m_scene) {
        m_previewLabel->setMinimumSize(1, 1);
        m_previewLabel->resize(m_previewScrollArea->maximumViewportSize());
    }
    m_previewLabel->setPlaceholder(entry.preview, tr("Library preview"));
}

bool MainWindow::openLibrary(const QString &folder)
{
    if (!m_library.open(folder)) {
        return false;
    }
    m_catalog.open(folder);
    m_folderPanel->setCatalogShown(m_catalog.isOpen());
    refreshCatalogChoices();
    QSettings settings = appSettings();
    settings.setValue(QStringLiteral("ui/libraryPath"), folder);
    QStringList recent = settings.value(QStringLiteral("ui/recentLibraries")).toStringList();
    recent.removeAll(folder);
    recent.prepend(folder);
    while (recent.size() > kMaximumRecentLibraries) {
        recent.removeLast();
    }
    settings.setValue(QStringLiteral("ui/recentLibraries"), recent);
    rebuildLibraryMenu();
    m_snapshotPath.clear();
    showStatus(tr("Library: %1").arg(QDir::toNativeSeparators(folder)));
    // The list shows the previews of the library that is open.
    if (!m_listFolder.isEmpty() && !m_busy) {
        loadFolder(m_listFolder);
    }
    return true;
}

void MainWindow::chooseNewLibrary()
{
    const QString parent = QFileDialog::getExistingDirectory(
        this, tr("Choose the folder to create the library in"),
        QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
    if (parent.isEmpty()) {
        return;
    }
    const QString folder = PreviewLibrary::createIn(parent);
    if (folder.isEmpty() || !openLibrary(folder)) {
        QMessageBox::warning(this, tr("New Library"),
                             tr("A library could not be created in %1.")
                                 .arg(QDir::toNativeSeparators(parent)));
    }
}

void MainWindow::chooseExistingLibrary()
{
    const QString start = m_library.isOpen()
        ? QFileInfo(m_library.folder()).absolutePath()
        : QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    QString folder = QFileDialog::getExistingDirectory(this, tr("Open Library"), start);
    if (folder.isEmpty()) {
        return;
    }
    // The folder that holds the library is accepted as well.
    if (!PreviewLibrary::isLibrary(folder)) {
        const QStringList inside = QDir(folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &name : inside) {
            if (PreviewLibrary::isLibrary(QDir(folder).filePath(name))) {
                folder = QDir(folder).filePath(name);
                break;
            }
        }
    }
    if (!openLibrary(folder)) {
        QMessageBox::warning(this, tr("Open Library"),
                             tr("%1 is not a library. Use New Library to create one.")
                                 .arg(QDir::toNativeSeparators(folder)));
    }
}

void MainWindow::rebuildLibraryMenu()
{
    m_libraryMenu->clear();
    QAction *current = m_libraryMenu->addAction(
        m_library.isOpen() ? QDir::toNativeSeparators(m_library.folder()) : tr("No library open"));
    current->setEnabled(false);
    m_libraryMenu->addSeparator();
    connect(m_libraryMenu->addAction(tr("New Library...")), &QAction::triggered, this,
            &MainWindow::chooseNewLibrary);
    connect(m_libraryMenu->addAction(tr("Open Library...")), &QAction::triggered, this,
            &MainWindow::chooseExistingLibrary);

    QMenu *recentMenu = m_libraryMenu->addMenu(tr("Recent Libraries"));
    const QStringList recent =
        appSettings().value(QStringLiteral("ui/recentLibraries")).toStringList();
    for (const QString &folder : recent) {
        if (folder == m_library.folder() || !PreviewLibrary::isLibrary(folder)) {
            continue;
        }
        connect(recentMenu->addAction(QDir::toNativeSeparators(folder)), &QAction::triggered,
                this, [this, folder]() { openLibrary(folder); });
    }
    recentMenu->setEnabled(!recentMenu->isEmpty());

    m_libraryMenu->addSeparator();
    QAction *catalogAction = m_libraryMenu->addAction(tr("Add Folder to Catalog..."));
    catalogAction->setEnabled(m_library.isOpen());
    catalogAction->setToolTip(
        tr("Records every image of a folder and its subfolders in the catalog, so the "
           "search finds them."));
    connect(catalogAction, &QAction::triggered, this, &MainWindow::catalogFolderTree);
    QAction *checkAction = m_libraryMenu->addAction(tr("Check and Clean Up Library..."));
    checkAction->setEnabled(m_library.isOpen());
    checkAction->setToolTip(
        tr("Checks every entry and removes those whose image is gone or has changed."));
    connect(checkAction, &QAction::triggered, this, &MainWindow::checkLibrary);
    QAction *clearAction = m_libraryMenu->addAction(tr("Clear Library..."));
    clearAction->setEnabled(m_library.isOpen());
    connect(clearAction, &QAction::triggered, this, [this]() {
        if (QMessageBox::question(this, tr("Clear Library"),
                                  tr("Delete all previews of this library? They are made again "
                                     "from the raw files when a folder is listed."))
            != QMessageBox::Yes) {
            return;
        }
        m_library.clear();
        m_snapshotPath.clear();
        if (!m_listFolder.isEmpty() && !m_busy) {
            loadFolder(m_listFolder);
        }
    });
}

void MainWindow::startSession()
{
    // The library used last, or another one known from before.
    QStringList candidates = {appSettings().value(QStringLiteral("ui/libraryPath")).toString()};
    candidates += appSettings().value(QStringLiteral("ui/recentLibraries")).toStringList();
    for (const QString &folder : candidates) {
        if (m_library.open(folder)) {
            m_catalog.open(folder);
            m_folderPanel->setCatalogShown(m_catalog.isOpen());
            refreshCatalogChoices();
            appSettings().setValue(QStringLiteral("ui/libraryPath"), folder);
            break;
        }
    }
    rebuildLibraryMenu();
    if (!m_library.isOpen()) {
        QMessageBox question(this);
        question.setWindowTitle(tr("Preview Library"));
        question.setText(tr("There is no preview library yet."));
        question.setInformativeText(
            tr("The library keeps a small preview of every image shown, so folders are "
               "listed quickly and developed images show their result in the list. "
               "Choose a folder to create it in; more libraries can be added later under "
               "Library. Without a library, the previews are read from the raw files each time."));
        QPushButton *chooseButton =
            question.addButton(tr("Choose Folder..."), QMessageBox::AcceptRole);
        question.addButton(tr("Not Now"), QMessageBox::RejectRole);
        question.exec();
        if (question.clickedButton() == chooseButton) {
            chooseNewLibrary();
        }
    }

    // The single-window layout opens the folder used last.
    const QString lastFolder = appSettings().value(QStringLiteral("ui/lastFolder")).toString();
    if (m_layoutMode == LayoutMode::Unified && !lastFolder.isEmpty()) {
        m_folderPanel->selectFolder(lastFolder);
    }
}

void MainWindow::loadFolder(const QString &folder)
{
    QStringList files;
    const QFileInfoList entries = QDir(folder).entryInfoList(
        QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &entry : entries) {
        const QString file = entry.absoluteFilePath();
        if (isSupportedInputFile(file)) {
            files.append(file);
        }
    }
    // The list, the grid and the preview always show the folder selected: a
    // folder without raw files empties them.

    cancelListLoad();
    // A folder takes the place of search results.
    m_searchActive = false;
    m_catalogView = false;
    m_searchMissing.clear();
    {
        const QSignalBlocker blocker(m_searchEdit);
        m_searchEdit->clear();
        m_catalogPanel->resetSearch();
    }
    m_fileList->clear();
    clearPreviewForEmptyList();
    m_pendingFolderFiles = files;
    if (!m_folderWatcher->directories().isEmpty()) {
        m_folderWatcher->removePaths(m_folderWatcher->directories());
    }
    m_folderWatcher->addPath(folder);
    m_listFolder = folder;
    m_knownFolderFiles = QSet<QString>(files.cbegin(), files.cend());
    m_arrivingFileSizes.clear();
    // Only a folder with images counts as used, for the next start and for
    // the recent folders.
    if (!files.isEmpty()) {
        appSettings().setValue(QStringLiteral("ui/lastFolder"), folder);
        m_folderPanel->noteFolderUsed(folder);
        showStatus(tr("Loading %1 file(s) from %2...")
                       .arg(files.size())
                       .arg(QDir::toNativeSeparators(folder)));
    }
    startListLoad(m_pendingFolderFiles);
}

// Reading the thumbnail and metadata of every file takes a while for a full
// memory card, so the list is filled a few files at a time.
void MainWindow::startListLoad(const QStringList &files)
{
    cancelListLoad();
    const int generation = m_listGeneration.load();
    m_listLoading = true;
    m_listTotal = static_cast<int>(files.size());
    m_listDone = 0;
    m_listNew = 0;
    m_listQueued = 0;
    if (files.isEmpty()) {
        finishListLoad();
        return;
    }
    m_listProgress->setRange(0, m_listTotal);
    m_listProgress->setValue(0);
    m_listProgress->show();

    // The worker works on its own handle of the library, which is only a path.
    const PreviewLibrary library = m_library;
    QThread *thread = QThread::create([this, files, generation, library]() {
        for (const QString &file : files) {
            // Not far ahead of the window, and not at all for a list that is gone.
            while (m_listQueued.load() > kListLoaderBacklog
                   && m_listGeneration.load() == generation) {
                QThread::msleep(5);
            }
            if (m_listGeneration.load() != generation) {
                return;
            }
            PreviewLibrary::Entry entry;
            QString problems;
            const bool known = library.isOpen() && library.load(file, entry);
            if (!known) {
                entry = readListEntryFromRaw(file, &problems);
            }
            ++m_listQueued;
            QMetaObject::invokeMethod(
                this,
                [this, generation, file, entry, known, problems]() {
                    onListFileLoaded(generation, file, entry, known, problems);
                },
                Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(
            this,
            [this, generation]() {
                if (generation == m_listGeneration.load()) {
                    finishListLoad();
                }
            },
            Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->setStackSize(kRenderThreadStackBytes);
    m_listThread = thread;
    thread->start();
}

void MainWindow::cancelListLoad()
{
    // A running loader notices that it is no longer the current one.
    ++m_listGeneration;
    m_listLoading = false;
    m_listProgress->hide();
}

void MainWindow::onListFileLoaded(int generation, const QString &file,
                                  const PreviewLibrary::Entry &entry, bool known,
                                  const QString &problems)
{
    --m_listQueued;
    if (generation != m_listGeneration.load()) {
        return;
    }
    if (!known) {
        ++m_listNew;
        if (m_library.isOpen() && !entry.preview.isNull()) {
            m_library.save(file, entry);
        }
    }
    addFileToList(file, &entry, problems);
    if (!m_fileList->currentItem() && m_fileList->count() > 0) {
        m_fileList->setCurrentRow(0);
    }
    m_listProgress->setValue(++m_listDone);
    // Not cleared after a few seconds like other status texts.
    m_statusClearTimer->stop();
    m_statusLabel->setText(m_listNew > 0 && m_catalog.isOpen()
                               ? tr("%1 of %2 images are being added to the catalog...")
                                     .arg(m_listDone)
                                     .arg(m_listTotal)
                               : tr("%1 of %2 images listed...").arg(m_listDone).arg(m_listTotal));
}

void MainWindow::finishListLoad()
{
    m_listLoading = false;
    m_listProgress->hide();
    int listed = 0;
    for (int row = 0; row < m_fileList->count(); ++row) {
        listed += isPassiveItem(m_fileList->item(row)) ? 0 : 1;
    }
    const int before = m_fileList->count();
    if (m_searchActive) {
        for (const ImageCatalog::Record &record : std::as_const(m_searchMissing)) {
            addMissingImageToList(record);
        }
        m_searchMissing.clear();
    } else {
        refreshMissingImages();
    }
    const int missing = m_fileList->count() - before;
    m_otherFilesShown.clear();
    refreshOtherFiles();
    refreshCatalogChoices();
    if (m_searchActive) {
        showStatus(missing > 0
                       ? tr("Found %1 image(s); %2 more are in the catalog but not within "
                            "reach.").arg(listed).arg(missing)
                       : tr("Found %1 image(s).").arg(listed));
    } else if (listed == 0 && missing == 0) {
        showStatus(m_otherFilesShown.isEmpty()
                       ? tr("No RAF or F200EXR RAW files in %1.")
                             .arg(QDir::toNativeSeparators(m_listFolder))
                       : tr("No RAF or F200EXR RAW files in %1; %2 other file(s) shown.")
                             .arg(QDir::toNativeSeparators(m_listFolder))
                             .arg(m_otherFilesShown.size()));
    } else if (m_listNew > 0 && m_catalog.isOpen()) {
        showStatus(tr("Listed %1 file(s), %2 of them new in the catalog.")
                       .arg(listed)
                       .arg(m_listNew));
    } else {
        showStatus(missing > 0
                       ? tr("Listed %1 file(s); %2 more are in the catalog but no longer "
                            "in the folder.").arg(listed).arg(missing)
                       : tr("Listed %1 file(s).").arg(listed));
    }
    updateControls(m_busy);
}

void MainWindow::refreshCatalogChoices()
{
    m_catalogPanel->setCatalogChoices(m_catalog.allKeywords(), m_catalog.allIsoValues());
}

void MainWindow::rescanFolder()
{
    if (m_listFolder.isEmpty()) {
        return;
    }
    // Not while a preview or conversion runs, or while the list is still filling.
    if (m_busy || m_listLoading) {
        m_folderRescanTimer->start();
        return;
    }

    QSet<QString> present;
    QStringList arrived;
    bool waiting = false;
    const QFileInfoList entries = QDir(m_listFolder).entryInfoList(
        QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &entry : entries) {
        const QString file = entry.absoluteFilePath();
        if (!isSupportedInputFile(file)) {
            continue;
        }
        present.insert(file);
        if (m_knownFolderFiles.contains(file)) {
            continue;
        }
        // Listed once the size is the same at two looks in a row.
        const auto seen = m_arrivingFileSizes.constFind(file);
        if (seen != m_arrivingFileSizes.constEnd() && seen.value() == entry.size()
            && entry.size() > 0) {
            arrived.append(file);
        } else {
            m_arrivingFileSizes.insert(file, entry.size());
            waiting = true;
        }
    }

    int removed = 0;
    for (int row = m_fileList->count() - 1; row >= 0; --row) {
        const QString file = listItemPath(m_fileList->item(row));
        if (isPassiveItem(m_fileList->item(row))) {
            continue;
        }
        if (QFileInfo(file).absolutePath() == m_listFolder && !present.contains(file)) {
            delete m_fileList->takeItem(row);
            ++removed;
        }
    }
    m_knownFolderFiles.intersect(present);
    for (const QString &file : arrived) {
        m_arrivingFileSizes.remove(file);
        m_knownFolderFiles.insert(file);
        addFileToList(file);
    }

    if (removed > 0 || !arrived.isEmpty()) {
        // A file that went stays visible in the grid as a missing image.
        refreshMissingImages();
        if (m_fileList->count() == 0) {
            clearPreviewForEmptyList();
        } else if (!m_fileList->currentItem()) {
            m_fileList->setCurrentRow(0);
        }
        showStatus(tr("Image list updated: %1 added, %2 removed.").arg(arrived.size()).arg(removed));
        updateControls(m_busy);
    }
    // Other files of the folder may have come or gone.
    refreshOtherFiles();
    // Sidecar files may have been copied in or deleted along with the images.
    for (int row = 0; row < m_fileList->count(); ++row) {
        updateDevelopBadge(m_fileList->item(row));
    }
    if (waiting) {
        m_folderRescanTimer->start();
    }
}

void MainWindow::onRemoveSelectedFiles()
{
    const QList<QListWidgetItem *> selectedItems = m_fileList->selectedItems();
    if (selectedItems.isEmpty()) {
        showStatus(tr("Please select a RAF file to remove."));
        return;
    }

    for (QListWidgetItem *item : selectedItems) {
        delete m_fileList->takeItem(m_fileList->row(item));
    }

    if (m_fileList->count() > 0 && !m_fileList->currentItem()) {
        m_fileList->setCurrentRow(0);
    }

    if (m_fileList->count() == 0) {
        clearPreviewForEmptyList();
    }
}

void MainWindow::onRemoveAllFiles()
{
    cancelListLoad();
    m_pendingFolderFiles.clear();
    if (m_fileList->count() == 0) {
        return;
    }

    m_fileList->clear();
    clearPreviewForEmptyList();
}

void MainWindow::clearPreviewForEmptyList()
{
    m_scene.reset();
    m_scenePath.clear();
    updateCompareReference();
    m_scopeScene.reset();
    m_adjustedDisplayImage = QImage();
    m_exposureScopeTimer->stop();
    m_previewLabel->clearScene();
    m_originalCanvas->clearScene();
    m_originalCanvas->unsetCursor();
    m_previewLabel->clear();
    m_previewLabel->setText(tr("Preview not generated."));
    m_previewLabel->unsetCursor();
    m_previewWindow->setWindowTitle(tr("Preview"));
    m_exposureToolsWindow->setSourceImage(QImage(), QRect());
}

void MainWindow::onSelectOutputFolder()
{
    QString folder = QFileDialog::getExistingDirectory(this,
                                                       tr("Select Output Folder"),
                                                       m_outputFolder->text());
    if (!folder.isEmpty()) {
        m_outputFolder->setText(folder);
    }
}

QString MainWindow::outputFolderFor(const QString &inputPath) const
{
    return m_outputInSourceFolderCheckBox->isChecked() ? QFileInfo(inputPath).absolutePath()
                                                       : m_outputFolder->text().trimmed();
}

bool MainWindow::convertOneFile(const QString &inputPath,
                                const QString &outputFolder,
                                const ConversionSettings &settings,
                                QString &error,
                                QString *outputPath)
{
    QString baseName = QFileInfo(inputPath).completeBaseName();
    QString suffix;
    suffix = QStringLiteral("_6MP_CFA");
    const QString dngPath = QDir(outputFolder).filePath(baseName + suffix + ".dng");
    showStatus(tr("Processing %1...").arg(QFileInfo(inputPath).fileName()));
    const QMutexLocker processorLocker(&m_processorMutex);
    if (!m_processor.process(inputPath, dngPath, settings, error)) {
        return false;
    }
    if (outputPath) {
        // With Export S/R Planes the merged image is one of three files.
        const QString mergedPath = dngPath.chopped(4) + QStringLiteral("_sr_merged.dng");
        *outputPath = !QFile::exists(dngPath) && QFile::exists(mergedPath) ? mergedPath : dngPath;
    }
    return true;
}

void MainWindow::refreshRawTherapeeAvailability()
{
    m_rawTherapeeAvailable = !RawTherapeeLink::executablePath().isEmpty();
    const QString missing =
        tr("RawTherapee was not found. Tools > Locate RawTherapee... points the application to it.");
    m_openInRawTherapeeCheckBox->setEnabled(!m_busy && m_rawTherapeeAvailable);
    m_openInRawTherapeeCheckBox->setToolTip(
        m_rawTherapeeAvailable
            ? tr("Opens the DNG in RawTherapee after Convert. After Convert All, RawTherapee "
                 "opens the output folder.")
            : missing);
    if (m_installRawTherapeeProfileAction) {
        m_installRawTherapeeProfileAction->setEnabled(m_rawTherapeeAvailable);
        m_installRawTherapeeProfileAction->setToolTip(m_rawTherapeeAvailable ? QString() : missing);
    }
}

void MainWindow::locateRawTherapee()
{
    const QString current = RawTherapeeLink::executablePath();
#if defined(Q_OS_MACOS)
    const QString startFolder = QStringLiteral("/Applications");
    const QString filter = tr("Applications (*.app)");
#else
    const QString startFolder = current.isEmpty() ? QDir::homePath() : QFileInfo(current).path();
    const QString filter = tr("RawTherapee (rawtherapee rawtherapee.exe);;All files (*)");
#endif
    const QString chosen =
        QFileDialog::getOpenFileName(this, tr("Locate RawTherapee"), startFolder, filter);
    if (chosen.isEmpty()) {
        return;
    }
    if (!RawTherapeeLink::setApplicationPath(chosen)) {
        QMessageBox::warning(this, tr("Locate RawTherapee"),
                             tr("This is not a RawTherapee application:\n%1").arg(chosen));
        return;
    }
    refreshRawTherapeeAvailability();
    showStatus(tr("RawTherapee: %1").arg(RawTherapeeLink::executablePath()));
}

void MainWindow::installRawTherapeeProfile()
{
    QString path;
    QString error;
    RawTherapeeLink::InstallResult result = RawTherapeeLink::installProfile(false, &path, &error);
    if (result == RawTherapeeLink::InstallResult::Differs) {
        const auto overwrite = QMessageBox::question(
            this, tr("Install RawTherapee Profile"),
            tr("RawTherapee already has a different profile of this name:\n%1\n\n"
               "Replace it with the one of this application?").arg(path));
        if (overwrite != QMessageBox::Yes) {
            return;
        }
        result = RawTherapeeLink::installProfile(true, &path, &error);
    }
    switch (result) {
    case RawTherapeeLink::InstallResult::Installed:
        QMessageBox::information(
            this, tr("Install RawTherapee Profile"),
            tr("The profile was copied to\n%1\n\nRawTherapee lists it as s3pro_dng in its "
               "processing profiles after its next start.").arg(path));
        break;
    case RawTherapeeLink::InstallResult::AlreadyInstalled:
        QMessageBox::information(this, tr("Install RawTherapee Profile"),
                                 tr("The profile is already installed:\n%1").arg(path));
        break;
    case RawTherapeeLink::InstallResult::Failed:
        QMessageBox::warning(this, tr("Install RawTherapee Profile"), error);
        break;
    case RawTherapeeLink::InstallResult::Differs:
        break;
    }
}

void MainWindow::openConvertedInRawTherapee(const QStringList &dngPaths)
{
    if (dngPaths.isEmpty() || !m_openInRawTherapeeCheckBox->isChecked()) {
        return;
    }
    QString error;
    const QString target = dngPaths.size() == 1 ? dngPaths.first()
                                                : QFileInfo(dngPaths.first()).path();
    if (!RawTherapeeLink::open(target, &error)) {
        refreshRawTherapeeAvailability();
        showStatus(tr("Conversion completed. %1").arg(error));
    }
}

void MainWindow::onConvertCurrent()
{
    cancelPrefetch();
    if (m_fileList->count() == 0) {
        showStatus(tr("Please add at least one RAF file."));
        return;
    }

    QListWidgetItem *currentItem = m_fileList->currentItem();
    if (!currentItem || isPassiveItem(currentItem)) {
        showStatus(tr("Please select a RAF file from the list."));
        return;
    }

    const QString inputPath = listItemPath(currentItem);
    const QString outputFolder = outputFolderFor(inputPath);
    if (outputFolder.isEmpty()) {
        showStatus(tr("Please select an output folder."));
        return;
    }

    // If the selected file hasn't been previewed yet, render preview first
    if (m_lastPreviewedInputPath != inputPath) {
        showStatus(tr("Rendering preview for %1...").arg(QFileInfo(inputPath).fileName()));
        m_busy = true;
        updateControls(true);
        QCoreApplication::processEvents();

        QString error;
        superccd::SceneImagePtr scene;
        const QMutexLocker processorLocker(&m_processorMutex);
        if (!m_processor.renderScene(inputPath, currentSettings(), scene, error)) {
            showStatus(tr("Preview failed: %1").arg(error));
            m_busy = false;
            updateControls(false);
            return;
        }
        setCurrentScene(std::move(scene), inputPath);
        updatePreviewDisplay();
        showStatus(tr("Preview rendered. Proceeding with conversion..."));
    }

    m_busy = true;
    updateControls(true);
    QCoreApplication::processEvents();
    const ConversionSettings settings = currentSettings();
    bool success = true;
    QStringList converted;

    try {
        QString error;
        QString dngPath;
        if (convertOneFile(m_lastPreviewedInputPath, outputFolder, settings, error, &dngPath)) {
            converted.append(dngPath);
        } else {
            showStatus(tr("Failed: %1").arg(error));
            success = false;
        }
    } catch (const std::exception &ex) {
        QString logPath = QDir(QCoreApplication::applicationDirPath()).filePath("last_error.log");
        QFile f(logPath);
        if (f.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << QDateTime::currentDateTime().toString(Qt::ISODate) << " - Exception: " << ex.what() << "\n";
            f.close();
        }
        showStatus(tr("An unexpected error occurred. See last_error.log."));
        success = false;
    } catch (...) {
        QString logPath = QDir(QCoreApplication::applicationDirPath()).filePath("last_error.log");
        QFile f(logPath);
        if (f.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << QDateTime::currentDateTime().toString(Qt::ISODate) << " - Unknown exception\n";
            f.close();
        }
        showStatus(tr("An unexpected error occurred. See last_error.log."));
        success = false;
    }

    if (success) {
        showStatus(tr("Conversion completed."));
        openConvertedInRawTherapee(converted);
    }

    m_busy = false;
    updateControls(false);
}

void MainWindow::onConvertAll()
{
    cancelPrefetch();
    if (m_fileList->count() == 0) {
        showStatus(tr("Please add at least one RAF file."));
        return;
    }

    if (outputFolderFor(QString()).isEmpty() && !m_outputInSourceFolderCheckBox->isChecked()) {
        showStatus(tr("Please select an output folder."));
        return;
    }

    m_busy = true;
    updateControls(true);
    QCoreApplication::processEvents();
    const ConversionSettings settings = currentSettings();
    bool success = true;
    QStringList converted;

    try {
        for (int i = 0; i < m_fileList->count(); ++i) {
            if (isPassiveItem(m_fileList->item(i))) {
                continue;
            }
            QString error;
            const QString inputPath = listItemPath(m_fileList->item(i));
            QString dngPath;
            if (!convertOneFile(inputPath, outputFolderFor(inputPath), settings, error, &dngPath)) {
                showStatus(tr("Failed: %1").arg(error));
                success = false;
                break;
            }
            converted.append(dngPath);
        }
    } catch (const std::exception &ex) {
        QString logPath = QDir(QCoreApplication::applicationDirPath()).filePath("last_error.log");
        QFile f(logPath);
        if (f.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << QDateTime::currentDateTime().toString(Qt::ISODate) << " - Exception: " << ex.what() << "\n";
            f.close();
        }
        showStatus(tr("An unexpected error occurred. See last_error.log."));
        success = false;
    } catch (...) {
        QString logPath = QDir(QCoreApplication::applicationDirPath()).filePath("last_error.log");
        QFile f(logPath);
        if (f.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << QDateTime::currentDateTime().toString(Qt::ISODate) << " - Unknown exception\n";
            f.close();
        }
        showStatus(tr("An unexpected error occurred. See last_error.log."));
        success = false;
    }

    if (success) {
        showStatus(tr("Conversion completed."));
        openConvertedInRawTherapee(converted);
    }

    m_busy = false;
    updateControls(false);
}

void MainWindow::onExportRaf(bool allFiles)
{
    cancelPrefetch();
    QStringList inputs;
    if (allFiles) {
        for (int i = 0; i < m_fileList->count(); ++i) {
            if (m_fileList->item(i)->data(kItemIsF200RawRole).toBool()) {
                inputs.append(listItemPath(m_fileList->item(i)));
            }
        }
    } else if (const QListWidgetItem *current = m_fileList->currentItem();
               current && current->data(kItemIsF200RawRole).toBool()) {
        inputs.append(listItemPath(current));
    }
    if (inputs.isEmpty()) {
        showStatus(tr("RAF export works on FinePix F200EXR RAW files. Select one first."));
        return;
    }

    if (outputFolderFor(QString()).isEmpty() && !m_outputInSourceFolderCheckBox->isChecked()) {
        showStatus(tr("Please select an output folder."));
        return;
    }

    m_busy = true;
    updateControls(true);
    int exported = 0;
    QStringList failures;
    for (const QString &inputPath : inputs) {
        const QFileInfo info(inputPath);
        showStatus(tr("Exporting %1 as RAF (%2 of %3)...")
                       .arg(info.fileName())
                       .arg(exported + failures.size() + 1)
                       .arg(inputs.size()));
        QCoreApplication::processEvents();
        const QString outputPath =
            QDir(outputFolderFor(inputPath)).filePath(info.completeBaseName() + QStringLiteral(".RAF"));
        QString error;
        if (QFileInfo(outputPath) == info) {
            // A RAF exported next to itself would be overwritten while it is read.
            failures.append(tr("%1: the export would replace the file itself")
                                .arg(info.fileName()));
            continue;
        }
        const QMutexLocker processorLocker(&m_processorMutex);
        if (m_processor.exportRaf(inputPath, outputPath, error)) {
            ++exported;
        } else {
            failures.append(QStringLiteral("%1: %2").arg(info.fileName(), error));
        }
    }
    m_busy = false;
    updateControls(false);

    if (failures.isEmpty()) {
        showStatus(tr("Exported %1 RAF file(s) to %2.")
                       .arg(exported)
                       .arg(outputFolderFor(inputs.first())));
    } else {
        showStatus(tr("Exported %1 RAF file(s); %2 failed. %3")
                       .arg(exported)
                       .arg(failures.size())
                       .arg(failures.first()));
    }
}

void MainWindow::onUpdatePreview()
{
    startPreviewRender();
}

void MainWindow::startPreviewRender()
{
    QListWidgetItem *current = m_fileList->currentItem();
    if (!current) {
        showStatus(tr("Please select a RAF file from the list."));
        return;
    }
    if (isPassiveItem(current)) {
        return;
    }
    // Conversions and exports run on this thread with the controls locked; a
    // preview asked for meanwhile is dropped.
    if (m_busy) {
        return;
    }
    if (m_rendering) {
        m_renderPending = true;
        m_renderSuperseded = true;
        return;
    }
    const QString inputPath = listItemPath(current);
    const ConversionSettings settings = currentSettings();
    m_prefetchTimer->stop();
    if (m_prefetching && m_prefetchPath != inputPath) {
        // Another image is being developed in advance: this one comes first.
        m_prefetchCancel = true;
    }

    m_rendering = true;
    m_renderPending = false;
    m_renderSuperseded = false;
    showStatus(tr("Rendering preview for %1...").arg(QFileInfo(inputPath).fileName()));

    QThread *thread = QThread::create([this, inputPath, settings]() {
        QString error;
        superccd::SceneImagePtr scene;
        bool rendered = false;
        {
            const QMutexLocker locker(&m_processorMutex);
            // Noise reduction takes about as long as everything before it.
            // Unless the finished scene is at hand, the image is therefore
            // shown without it first and replaced when it is done.
            const bool reducesNoise =
                settings.lumaNoiseReduction > 0.0 || settings.chromaNoiseReduction > 0.0;
            bool skipFinal = false;
            if (reducesNoise && !m_processor.hasFinishedScene(inputPath, settings)) {
                ConversionSettings quickSettings = settings;
                quickSettings.lumaNoiseReduction = 0.0;
                quickSettings.chromaNoiseReduction = 0.0;
                superccd::SceneImagePtr quickScene;
                if (m_processor.renderScene(inputPath, quickSettings, quickScene, error, false)) {
                    QMetaObject::invokeMethod(
                        this, [this, inputPath, quickScene]() { onRenderStage(inputPath, quickScene); },
                        Qt::QueuedConnection);
                    // A newer request is waiting: its render replaces this one.
                    skipFinal = m_renderSuperseded.load();
                } else {
                    skipFinal = true;
                }
            }
            if (!skipFinal) {
                error.clear();
                rendered = m_processor.renderScene(inputPath, settings, scene, error);
            }
        }
        if (!rendered) {
            scene.reset();
        }
        QMetaObject::invokeMethod(
            this, [this, inputPath, scene, error]() { onRenderFinished(inputPath, scene, error); },
            Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    // The raw decoder keeps large objects on the stack: the default stack of a
    // secondary thread (512 KB on macOS) is too small for it.
    thread->setStackSize(kRenderThreadStackBytes);
    m_renderThread = thread;
    thread->start();
}

void MainWindow::showRenderedScene(superccd::SceneImagePtr scene, const QString &inputPath)
{
    bool shouldResetViewport = !m_scene
        || m_scene->width != scene->width
        || m_scene->height != scene->height
        || m_lastPreviewedInputPath != inputPath;
    // The preview methods render the same image at different pixel sizes
    // (12 MP and 6 MP). The zoom is a percentage of the image pixels, so it is
    // converted here: the subject then keeps its size and place on screen.
    if (m_scene && m_scenePath == inputPath && scene->width > 0 && scene->height > 0
        && m_scene->width != scene->width) {
        const double scale = static_cast<double>(m_scene->width) / scene->width;
        const double heightScale = static_cast<double>(m_scene->height) / scene->height;
        // Only for the same framing; a rotated preview has other proportions.
        if (std::abs(scale - heightScale) < 0.02 * scale) {
            const int zoom = std::clamp(
                static_cast<int>(std::lround(m_previewZoomSlider->value() * scale)),
                m_previewZoomSlider->minimum(), m_previewZoomSlider->maximum());
            const QSignalBlocker sliderBlocker(m_previewZoomSlider);
            const QSignalBlocker spinBoxBlocker(m_previewZoomSpinBox);
            m_previewZoomSlider->setValue(zoom);
            m_previewZoomSpinBox->setValue(zoom);
            shouldResetViewport = false;
        }
    }
    // Taken before the new scene resizes the canvas, which moves the scroll bars.
    const QPointF viewCenter = previewViewCenter();
    setCurrentScene(std::move(scene), inputPath);
    updatePreviewDisplay(!shouldResetViewport, shouldResetViewport ? nullptr : &viewCenter);
}

void MainWindow::onRenderStage(const QString &inputPath, superccd::SceneImagePtr scene)
{
    // The selection may have moved on while the worker was busy.
    if (!m_fileList->currentItem() || listItemPath(m_fileList->currentItem()) != inputPath) {
        return;
    }
    showRenderedScene(std::move(scene), inputPath);
    updateControls(m_busy);
    showStatus(tr("Reducing noise for %1...").arg(QFileInfo(inputPath).fileName()));
}

void MainWindow::onRenderFinished(const QString &inputPath, superccd::SceneImagePtr scene,
                                  const QString &error)
{
    m_rendering = false;
    const bool selected = m_fileList->currentItem()
        && listItemPath(m_fileList->currentItem()) == inputPath;
    if (scene && selected) {
        showRenderedScene(std::move(scene), inputPath);
        showStatus(tr("Preview updated."));
    } else if (!scene && selected && !error.isEmpty()) {
        m_whiteBalancePickerButton->setChecked(false);
        m_previewLabel->clearScene();
        m_originalCanvas->clearScene();
        m_previewLabel->setText(tr("Preview failed."));
        m_previewWindow->setWindowTitle(tr("Preview - Failed"));
        showStatus(tr("Preview failed: %1").arg(error));
    }
    updateControls(m_busy);
    if (m_renderPending) {
        m_renderPending = false;
        startPreviewRender();
    } else if (selected && m_scene) {
        m_prefetchTimer->start();
    }
}

bool MainWindow::settingsForListItem(const QListWidgetItem *item,
                                     ConversionSettings &settings) const
{
    const QString path = listItemPath(item);
    if (path.isEmpty() || !m_imageSettingsManager) {
        return false;
    }
    // As loadImageSettingsForCurrentFile() chooses them.
    QJsonObject state = m_imageSettingsManager->loadImageSettings(path);
    if (state.isEmpty()) {
        state = m_presetManager->loadPreset(PresetManager::kDefaultPresetName);
    }
    if (state.isEmpty()) {
        const QStringList presets = m_presetManager->availablePresets();
        if (!presets.isEmpty()) {
            state = m_presetManager->loadPreset(presets.first());
        }
    }
    if (state.isEmpty()) {
        // Such an image takes over what the controls hold when it is selected.
        return false;
    }
    settings = asHeldByControls(conversionSettingsFromJson(state));
    // What is not stored with the image comes from the controls, as in
    // currentSettings(). The rotation is the one the camera recorded.
    settings.previewMethod = currentPreviewMethod();
    const int rotationIndex =
        m_previewRotationCombo->findData(item->data(kItemPreviewRotationRole).toInt());
    settings.previewRotation =
        m_previewRotationCombo->itemData(rotationIndex >= 0 ? rotationIndex : 0).toInt();
    settings.linearChromaSuppression = 1.0;
    settings.exportPlaneImages = m_exportPlaneImagesCheckBox->isChecked();
    return true;
}

void MainWindow::startPrefetch()
{
    if (m_busy || m_rendering || m_prefetching || !m_autoPreviewCheckBox->isChecked()
        || m_centerView != CenterView::Preview || !hasCurrentPreview()) {
        return;
    }
    // The neighbor in the direction of browsing, otherwise the one behind.
    const int row = m_fileList->currentRow();
    const QListWidgetItem *next = nullptr;
    for (const int candidate : {row + m_browseStep, row - m_browseStep}) {
        const QListWidgetItem *item = m_fileList->item(candidate);
        if (item && !isPassiveItem(item)) {
            next = item;
            break;
        }
    }
    ConversionSettings settings;
    if (!next || !settingsForListItem(next, settings)) {
        return;
    }
    const QString inputPath = listItemPath(next);
    m_prefetching = true;
    m_prefetchPath = inputPath;
    m_prefetchCancel = false;
    QThread *thread = QThread::create([this, inputPath, settings]() {
        {
            const QMutexLocker locker(&m_processorMutex);
            QString error;
            // A file that cannot be developed reports that when it is selected.
            m_processor.prefetchScene(inputPath, settings, m_prefetchCancel, error);
        }
        QMetaObject::invokeMethod(this, [this]() { onPrefetchFinished(); }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->setStackSize(kRenderThreadStackBytes);
    m_prefetchThread = thread;
    thread->start();
}

void MainWindow::onPrefetchFinished()
{
    m_prefetching = false;
    m_prefetchPath.clear();
    // What the controls apply to could not be asked while the processor was busy.
    updateControls(m_busy);
}

void MainWindow::cancelPrefetch()
{
    m_prefetchTimer->stop();
    m_prefetchCancel = true;
}

void MainWindow::waitForRender()
{
    m_renderPending = false;
    m_renderSuperseded = true;
    if (m_renderThread) {
        m_renderThread->wait();
    }
    cancelPrefetch();
    if (m_prefetchThread) {
        m_prefetchThread->wait();
    }
    if (m_catalogThread) {
        m_catalogThread->wait();
    }
    if (m_tileThread) {
        m_tileThread->wait();
    }
    m_referencePendingRaw.clear();
    if (m_referenceThread) {
        m_referenceThread->wait();
    }
    m_scopePending = false;
    if (m_scopeThread) {
        m_scopeThread->wait();
    }
    cancelListLoad();
    if (m_listThread) {
        m_listThread->wait();
    }
    if (m_otherFilesThread) {
        m_otherFilesThread->wait();
    }
}

MainWindow::~MainWindow()
{
    // The worker uses members of this window.
    waitForRender();
}

void MainWindow::setCurrentScene(superccd::SceneImagePtr scene, const QString &inputPath)
{
    m_scene = std::move(scene);
    m_previewLabel->setScene(m_scene);
    m_originalCanvas->setScene(m_scene);
    m_originalCanvas->setCursor(Qt::OpenHandCursor);
    setTemperatureKelvin(m_temperatureKelvin);
    m_lastPreviewedInputPath = inputPath;
    m_scenePath = inputPath;
    updateCompareReference();
    m_previewWindow->setWindowTitle(
        tr("Preview - %1").arg(QFileInfo(inputPath).fileName()));
    m_adjustedDisplayImage = QImage();
    m_scopeScene.reset();
}

void MainWindow::onExportPreview()
{
    QListWidgetItem *current = m_fileList->currentItem();
    if (!current || !m_scene) {
        showStatus(tr("Please render a preview before exporting."));
        return;
    }

    const QString inputPath = listItemPath(current);
    if (inputPath != m_lastPreviewedInputPath) {
        showStatus(tr("Please update the preview for the selected RAF file before exporting."));
        return;
    }

    QSettings settingsStore = appSettings();
    const QString fallbackFolder = !m_outputFolder->text().trimmed().isEmpty()
        ? m_outputFolder->text().trimmed()
        : QFileInfo(inputPath).absolutePath();
    QString initialFolder = settingsStore.value(QStringLiteral("previewExport/folder"), fallbackFolder).toString();
    if (initialFolder.isEmpty()) {
        initialFolder = fallbackFolder;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Export Preview"));
    dialog.setModal(true);

    QFormLayout *layout = new QFormLayout(&dialog);
    QLineEdit *folderEdit = new QLineEdit(initialFolder, &dialog);
    QPushButton *browseButton = new QPushButton(tr("Browse..."), &dialog);
    QHBoxLayout *folderLayout = new QHBoxLayout;
    folderLayout->addWidget(folderEdit, 1);
    folderLayout->addWidget(browseButton);
    layout->addRow(tr("Folder:"), folderLayout);

    QComboBox *formatComboBox = new QComboBox(&dialog);
    formatComboBox->addItem(tr("JPEG"), static_cast<int>(PreviewExportFormat::Jpeg));
    formatComboBox->addItem(tr("16-bit TIFF"), static_cast<int>(PreviewExportFormat::Tiff16));
    const int exportFormatSetting = settingsStore.value(
        QStringLiteral("previewExport/format"),
        static_cast<int>(PreviewExportFormat::Jpeg)).toInt();
    const int exportFormatIndex = formatComboBox->findData(exportFormatSetting);
    formatComboBox->setCurrentIndex(exportFormatIndex >= 0 ? exportFormatIndex : 0);
    layout->addRow(tr("Format:"), formatComboBox);

    QSpinBox *qualitySpinBox = new QSpinBox(&dialog);
    qualitySpinBox->setRange(1, 100);
    qualitySpinBox->setValue(std::clamp(settingsStore.value(QStringLiteral("previewExport/quality"), 90).toInt(), 1, 100));
    qualitySpinBox->setSuffix(tr("%"));
    layout->addRow(tr("JPEG quality:"), qualitySpinBox);
    QWidget *qualityLabel = layout->labelForField(qualitySpinBox);
    const auto updateQualityAvailability = [formatComboBox, qualitySpinBox, qualityLabel]() {
        const bool jpegSelected =
            formatComboBox->currentData().toInt() == static_cast<int>(PreviewExportFormat::Jpeg);
        qualitySpinBox->setEnabled(jpegSelected);
        if (qualityLabel) {
            qualityLabel->setEnabled(jpegSelected);
        }
    };
    connect(formatComboBox,
            &QComboBox::currentIndexChanged,
            &dialog,
            [updateQualityAvailability](int) { updateQualityAvailability(); });
    updateQualityAvailability();

    // The choice follows the developed image, not the method: an image at about
    // 6 MP already (AMaZE on S3/S5 Pro, one F200EXR set, EXR DR) is exported as
    // it is, since resampling it by a few percent would only cost sharpness.
    QComboBox *sizeComboBox = new QComboBox(&dialog);
    const double megapixels = m_scene
        ? static_cast<double>(m_scene->width) * static_cast<double>(m_scene->height) / 1.0e6
        : 0.0;
    sizeComboBox->addItem(tr("Full size (%1 MP)").arg(megapixels, 0, 'f', 1),
                          static_cast<int>(PreviewExportSize::FullSize));
    if (m_scene && std::min(m_scene->width, m_scene->height) > kPreviewExportSixMpShortSide * 5 / 4) {
        sizeComboBox->addItem(tr("6 MP"), static_cast<int>(PreviewExportSize::SixMp));
    } else {
        sizeComboBox->setEnabled(false);
    }
    const int exportSizeSetting = settingsStore.contains(QStringLiteral("previewExport/size"))
        ? settingsStore.value(QStringLiteral("previewExport/size"), static_cast<int>(PreviewExportSize::FullSize)).toInt()
        : (settingsStore.value(QStringLiteral("previewExport/export6Mp"), false).toBool()
               ? static_cast<int>(PreviewExportSize::SixMp)
               : static_cast<int>(PreviewExportSize::FullSize));
    const int exportSizeIndex = sizeComboBox->findData(exportSizeSetting);
    sizeComboBox->setCurrentIndex(exportSizeIndex >= 0 ? exportSizeIndex : 0);
    layout->addRow(tr("Export size:"), sizeComboBox);

    QCheckBox *includeExifCheckBox = new QCheckBox(tr("Include EXIF metadata"), &dialog);
    includeExifCheckBox->setChecked(
        settingsStore.value(QStringLiteral("previewExport/includeExif"), true).toBool());
    layout->addRow(QString(), includeExifCheckBox);

    QDialogButtonBox *buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addRow(buttonBox);

    connect(browseButton, &QPushButton::clicked, &dialog, [&dialog, folderEdit]() {
        const QString folder = QFileDialog::getExistingDirectory(&dialog,
                                                                 QObject::tr("Select Export Folder"),
                                                                 folderEdit->text().trimmed());
        if (!folder.isEmpty()) {
            folderEdit->setText(folder);
        }
    });
    connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const QString targetFolder = folderEdit->text().trimmed();
    if (targetFolder.isEmpty()) {
        showStatus(tr("Please select an export folder."));
        return;
    }

    QDir dir;
    if (!dir.mkpath(targetFolder)) {
        showStatus(tr("Could not create export folder."));
        return;
    }

    const PreviewExportSize exportSize = static_cast<PreviewExportSize>(sizeComboBox->currentData().toInt());
    const PreviewExportFormat exportFormat =
        static_cast<PreviewExportFormat>(formatComboBox->currentData().toInt());
    const bool includeExif = includeExifCheckBox->isChecked();
    const QString exportSizeSuffix = exportSize == PreviewExportSize::SixMp || !m_scene
        ? QStringLiteral("_6MP")
        : QStringLiteral("_%1MP").arg(std::lround(static_cast<double>(m_scene->width) *
                                                  static_cast<double>(m_scene->height) / 1.0e6));
    const QString extension = exportFormat == PreviewExportFormat::Tiff16
        ? QStringLiteral(".tif")
        : QStringLiteral(".jpg");
    const QString outputPath = QDir(targetFolder).filePath(QFileInfo(inputPath).completeBaseName()
                                                           + QStringLiteral("_preview")
                                                           + exportSizeSuffix
                                                           + extension);
    if (QFile::exists(outputPath)) {
        const auto overwrite = QMessageBox::question(this,
                                                     tr("Overwrite Preview"),
                                                     tr("The file already exists:\n%1\n\nOverwrite it?").arg(outputPath));
        if (overwrite != QMessageBox::Yes) {
            return;
        }
    }

    // Sharpening is the last step at the final size, so an image that gets resized
    // is sharpened afterwards. One already at its final size, such as AMaZE, is
    // sharpened by the renderer, with the noise protection the preview shows.
    superccd::EditParams exportParams = currentEditParams();
    const double sharpening = exportParams.sharpenAmount;
    const bool resizing = m_scene && exportSize != PreviewExportSize::FullSize
        && std::min(m_scene->width, m_scene->height) > kPreviewExportSixMpShortSide;
    if (resizing) {
        exportParams.sharpenAmount = 0.0;
    }
    QImage exportImage = m_scene
        ? PreviewImageProcessing::renderFull16(*m_scene, exportParams)
        : QImage();
    if (exportImage.isNull()) {
        showStatus(tr("Preview export failed."));
        return;
    }

    exportImage = resizeForPreviewExport(exportImage, exportSize);
    if (exportImage.isNull()) {
        showStatus(tr("Preview export resize failed."));
        return;
    }
    if (resizing) {
        // The radius follows the image to its exported size.
        const double sigma = exportParams.sharpenGaussian
            ? exportParams.sharpenRadius * m_scene->detailScale * exportImage.width()
                  / std::max(m_scene->width, 1)
            : 0.0;
        PreviewImageProcessing::sharpen16(exportImage, sharpening, sigma);
    }

    SuperCCDMetadata exportMetadata;
    const SuperCCDMetadata *exportMetadataPtr = nullptr;
    if (includeExif && exportFormat == PreviewExportFormat::Tiff16) {
        QString metadataReadError;
        if (!SuperCCDProcessor::readMetadata(inputPath, exportMetadata, &metadataReadError)) {
            showStatus(tr("Could not read EXIF metadata from source RAF: %1").arg(metadataReadError));
            return;
        }
        exportMetadataPtr = &exportMetadata;
    }

    const int quality = qualitySpinBox->value();
    if (exportFormat == PreviewExportFormat::Tiff16) {
        QString tiffError;
        if (!DngWriter::writeRgbTiff16(outputPath, exportImage, exportMetadataPtr, tiffError)) {
            QFile::remove(outputPath);
            showStatus(tr("Could not save 16-bit preview TIFF: %1").arg(tiffError));
            return;
        }
    } else {
        const QImage jpegImage = exportImage.convertToFormat(QImage::Format_RGB32);
        if (!jpegImage.save(outputPath, "JPG", quality)) {
            showStatus(tr("Could not save preview JPG."));
            return;
        }
    }

    if (includeExif) {
        QString metadataError;
        if (!SuperCCDProcessor::copyExifMetadata(inputPath, outputPath, &metadataError)) {
            QFile::remove(outputPath);
            showStatus(tr("Could not attach EXIF metadata: %1").arg(metadataError));
            return;
        }
    }

    settingsStore.setValue(QStringLiteral("previewExport/folder"), targetFolder);
    settingsStore.setValue(QStringLiteral("previewExport/quality"), quality);
    if (sizeComboBox->isEnabled()) {
        settingsStore.setValue(QStringLiteral("previewExport/size"), sizeComboBox->currentData().toInt());
    }
    settingsStore.setValue(QStringLiteral("previewExport/format"), formatComboBox->currentData().toInt());
    settingsStore.setValue(QStringLiteral("previewExport/includeExif"), includeExif);
    showStatus(tr("Preview exported to %1").arg(outputPath));
}

void MainWindow::updateControls(bool busy)
{
    // A control that loses the keyboard focus by being disabled passes it on,
    // and the scroll area of the settings scrolls to the control that receives
    // it. The settings stay where the user left them instead.
    QScrollBar *settingsScrollBar = m_settingsScrollArea->verticalScrollBar();
    const int settingsScrollPosition = settingsScrollBar->value();
    const auto keepSettingsPosition = qScopeGuard([settingsScrollBar, settingsScrollPosition]() {
        settingsScrollBar->setValue(settingsScrollPosition);
    });
    m_fileList->setEnabled(!busy);
    m_gridView->setEnabled(!busy);
    m_folderPanel->setEnabled(!busy);
    const bool ownOutputFolder = !m_outputInSourceFolderCheckBox->isChecked();
    m_outputFolder->setEnabled(!busy && ownOutputFolder);
    m_selectOutputFolderButton->setEnabled(!busy && ownOutputFolder);
    m_outputInSourceFolderCheckBox->setEnabled(!busy);
    m_rTransitionStartSlider->setEnabled(!busy);
    m_rTransitionStartSpinBox->setEnabled(!busy);
    m_rTransitionDelaySlider->setEnabled(!busy);
    m_rTransitionDelaySpinBox->setEnabled(!busy);
    m_rTransitionSmoothnessSlider->setEnabled(!busy);
    m_rTransitionSmoothnessSpinBox->setEnabled(!busy);
    m_previewZoomSlider->setEnabled(!busy);
    m_previewZoomSpinBox->setEnabled(!busy);
    m_whiteBalancePickerButton->setEnabled(!busy && hasCurrentPreview());
    for (const DevelopControl &control : m_developControls) {
        control.slider->setEnabled(!busy);
        control.spinBox->setEnabled(!busy);
    }
    m_reconstructCheckBox->setEnabled(!busy);
    m_sharpenMaskCombo->setEnabled(!busy);
    updateSharpenControls();
    m_temperatureSlider->setEnabled(!busy);
    m_temperatureSpinBox->setEnabled(!busy);
    m_temperatureAsShotButton->setEnabled(!busy);
    m_previewRotationCombo->setEnabled(!busy);
    m_correctPreviewOutliersCheckBox->setEnabled(!busy);
    updateImageControls();
    m_showPreviewButton->setEnabled(true);
    m_previewButton->setEnabled(!busy);
    const bool hasCurrentPreview = m_fileList->currentItem() != nullptr
        && m_scene
        && listItemPath(m_fileList->currentItem()) == m_lastPreviewedInputPath;
    m_exportPreviewButton->setEnabled(!busy && hasCurrentPreview);
    m_autoPreviewCheckBox->setEnabled(!busy);
    m_convertCurrentButton->setEnabled(!busy && m_fileList->currentItem() != nullptr
                                       && !isPassiveItem(m_fileList->currentItem()));
    m_convertAllButton->setEnabled(!busy);
    m_openInRawTherapeeCheckBox->setEnabled(!busy && m_rawTherapeeAvailable);
    bool anyF200 = false;
    for (int i = 0; i < m_fileList->count() && !anyF200; ++i) {
        anyF200 = m_fileList->item(i)->data(kItemIsF200RawRole).toBool();
    }
    const QListWidgetItem *current = m_fileList->currentItem();
    m_exportRafButton->setEnabled(!busy && current && current->data(kItemIsF200RawRole).toBool());
    m_exportAllRafButton->setEnabled(!busy && anyF200);
    m_presetCombo->setEnabled(!busy);
    m_savePresetButton->setEnabled(!busy);
    if (busy) {
        m_statusLabel->setText(tr("Processing..."));
    }
}

void MainWindow::showPreviewWindow()
{
    if (m_previewWindow->isMinimized()) {
        m_previewWindow->setWindowState(
            m_previewWindow->windowState() & ~Qt::WindowMinimized);
    }
    m_previewWindow->show();
    m_previewWindow->raise();
    m_previewWindow->activateWindow();
}

void MainWindow::onShowExposureToolsToggled(bool enabled)
{
    if (!m_exposureToolsWindow->isWindow()) {
        // Single-window layout: the tools are a panel above the settings.
        m_exposureToolsWindow->setVisible(enabled);
        if (enabled) {
            pushExposureToolsFromCache();
        }
        return;
    }
    if (enabled) {
        if (m_exposureToolsWindow->isMinimized()) {
            m_exposureToolsWindow->setWindowState(
                m_exposureToolsWindow->windowState() & ~Qt::WindowMinimized);
        }
        // Push the current preview (if any) so the scopes aren't blank when
        // first opened.
        pushExposureToolsFromCache();
        m_exposureToolsWindow->show();
        m_exposureToolsWindow->raise();
        m_exposureToolsWindow->activateWindow();
    } else {
        m_exposureToolsWindow->hide();
    }
}

QRect MainWindow::currentPreviewVisibleRect() const
{
    if (!m_scene || m_previewLabel->width() <= 0
        || m_previewLabel->height() <= 0) {
        return QRect();
    }
    const double zoom = static_cast<double>(m_previewZoomSlider->value()) / 100.0;
    if (zoom <= 0.0) {
        return QRect(0, 0, m_scene->width, m_scene->height);
    }
    // The scroll area's horizontal/vertical scroll values tell us which
    // portion of the canvas is on screen. Convert that to image coords.
    const QRect sceneRect(0, 0, m_scene->width, m_scene->height);
    const QPoint topLeftCanvas(
        m_previewScrollArea->horizontalScrollBar()->value(),
        m_previewScrollArea->verticalScrollBar()->value());
    const QSize viewportSize = m_previewScrollArea->viewport()->size();
    const int left = static_cast<int>(std::floor(topLeftCanvas.x() / zoom));
    const int top = static_cast<int>(std::floor(topLeftCanvas.y() / zoom));
    const int right = static_cast<int>(
        std::ceil((topLeftCanvas.x() + viewportSize.width()) / zoom));
    const int bottom = static_cast<int>(
        std::ceil((topLeftCanvas.y() + viewportSize.height()) / zoom));
    return QRect(QPoint(left, top), QPoint(right - 1, bottom - 1))
        .intersected(sceneRect);
}

void MainWindow::pushExposureToolsFromCache()
{
    if (!m_scene) {
        return;
    }

    // The scopes read tones, which sharpening does not move, so they skip it.
    superccd::EditParams params = currentEditParams();
    params.sharpenAmount = 0.0;
    const bool stale = m_adjustedDisplayImage.isNull()
        || m_scopeScene != m_scene
        || m_scopeParams != params;
    if (!stale) {
        m_exposureToolsWindow->setSourceImage(
            m_adjustedDisplayImage, currentPreviewVisibleRect());
        return;
    }
    // Rendering the whole scene takes a moment, so it is done off this thread.
    // A change made meanwhile is picked up when the running one is done.
    if (m_scopeRendering) {
        m_scopePending = true;
        return;
    }
    m_scopeRendering = true;
    m_scopePending = false;
    const superccd::SceneImagePtr scene = m_scene;
    QThread *thread = QThread::create([this, scene, params]() {
        const QImage image = PreviewImageProcessing::renderFull8(*scene, params);
        QMetaObject::invokeMethod(
            this, [this, scene, params, image]() { onScopeImageReady(scene, params, image); },
            Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->setStackSize(kRenderThreadStackBytes);
    m_scopeThread = thread;
    thread->start();
}

void MainWindow::onScopeImageReady(superccd::SceneImagePtr scene,
                                   const superccd::EditParams &params,
                                   const QImage &image)
{
    m_scopeRendering = false;
    const bool pending = m_scopePending;
    m_scopePending = false;
    // A result for a scene that is no longer shown is dropped.
    if (scene == m_scene && !image.isNull()) {
        m_adjustedDisplayImage = image;
        m_scopeScene = scene;
        m_scopeParams = params;
        m_exposureToolsWindow->setSourceImage(image, currentPreviewVisibleRect());
    }
    if (pending) {
        pushExposureToolsFromCache();
    }
}

void MainWindow::onPreviewZoomChanged(int value)
{
    Q_UNUSED(value);
    updatePreviewDisplay();
}

void MainWindow::onDevelopChanged()
{
    markPresetModified();
    updatePreviewDisplay();
}

void MainWindow::markDefectAt(const QPointF &canvasPosition)
{
    QListWidgetItem *current = m_fileList->currentItem();
    if (!current || !hasCurrentPreview() || !m_previewLabel->rect().contains(canvasPosition.toPoint())) {
        return;
    }
    const QPointF scenePoint = m_previewLabel->scenePosition(canvasPosition);
    QString message;
    bool marked = false;
    {
        const QMutexLocker processorLocker(&m_processorMutex);
        marked = m_processor.markSensorDefect(listItemPath(current), currentSettings(),
                                              scenePoint.x(), scenePoint.y(), message);
    }
    if (marked) {
        if (!m_removeDefectsCheckBox->isChecked()) {
            message += tr(" Turn on Remove dead pixels to apply it.");
        }
        onUpdatePreview();
    }
    showStatus(message);
}

void MainWindow::updateImageControls()
{
    QListWidgetItem *current = m_fileList->currentItem();
    const bool f200 = current && SuperCCDProcessor::isF200ExrRaw(listItemPath(current));
    m_markDefectButton->setEnabled(!m_busy && f200 && hasCurrentPreview());
    if (!m_markDefectButton->isEnabled()) {
        m_markDefectButton->setChecked(false);
    }
    m_learnDefectsButton->setEnabled(!m_busy && m_fileList->count() > 0);
    m_clearDefectsButton->setEnabled(!m_busy && f200);
    // Controls that do nothing for the selected image are disabled.
    // While the processor renders, the answer for this image from before is
    // used; the controls are updated again when the render ends.
    SuperCCDProcessor::ControlRelevance relevance;
    if (current) {
        const QString path = listItemPath(current);
        if (m_processorMutex.tryLock()) {
            m_controlRelevance = m_processor.controlRelevance(path, currentSettings());
            m_controlRelevancePath = path;
            m_processorMutex.unlock();
        }
        if (m_controlRelevancePath == path) {
            relevance = m_controlRelevance;
        }
    }
    const bool enable = !m_busy;
    // F200EXR files have one develop (AMaZE on each pixel set, then the merge
    // for the shot's mode); the S3/S5 Pro method choice does not apply.
    m_previewMethodRow->setEnabled(enable && relevance.previewMethod);
    m_previewMethodRow->setToolTip(relevance.previewMethod
                                       ? QString()
                                       : tr("FinePix F200EXR files are always demosaiced with AMaZE on each "
                                            "pixel set and then merged for the shot's mode."));
    const QString noTransition =
        tr("Not used for this image: only S3/S5 Pro files and F200EXR EXR DR shots merge two exposures.");
    for (QWidget *widget : std::initializer_list<QWidget *>{
             m_rTransitionStartSlider, m_rTransitionStartSpinBox, m_rTransitionDelaySlider,
             m_rTransitionDelaySpinBox, m_rTransitionSmoothnessSlider, m_rTransitionSmoothnessSpinBox,
             m_transitionCurveWidget}) {
        widget->setEnabled(enable && relevance.transition);
    }
    m_transitionCurveWidget->setToolTip(relevance.transition ? QString() : noTransition);
    m_rLumaNoiseReductionSlider->setEnabled(enable && relevance.rNoiseReduction);
    m_rLumaNoiseReductionSpinBox->setEnabled(enable && relevance.rNoiseReduction);
    m_exportPlaneImagesCheckBox->setEnabled(enable && relevance.planeExport);
    m_removeDefectsCheckBox->setEnabled(enable && relevance.sensorDefects);
    const QString noReconstruction = relevance.highlightReconstruction
        ? QString()
        : tr("Not used for this image: FinePix F200EXR highlights are rebuilt from the raw "
             "photosites while the image is developed.");
    m_reconstructCheckBox->setEnabled(enable && relevance.highlightReconstruction);
    m_reconstructCheckBox->setToolTip(relevance.highlightReconstruction
                                          ? m_reconstructToolTip
                                          : noReconstruction);
    for (Develop id : {Develop::ReconstructThreshold, Develop::ReconstructNeutralize}) {
        const DevelopControl &control = developControl(id);
        control.slider->setEnabled(enable && relevance.highlightReconstruction);
        control.spinBox->setEnabled(enable && relevance.highlightReconstruction);
    }
}

void MainWindow::onWhiteBalancePickerToggled(bool enabled)
{
    if (enabled && m_markDefectButton) {
        m_markDefectButton->setChecked(false);
    }
    m_previewDragging = false;
    m_whiteBalancePickerButton->setText(
        enabled ? tr("White Balance Picker: On") : tr("White Balance Picker: Off"));
    m_previewLabel->setWhiteBalancePickerEnabled(enabled);

    if (enabled) {
        const QPoint viewportCenter = m_previewScrollArea->viewport()->rect().center();
        const QPoint canvasCenter =
            m_previewLabel->mapFrom(m_previewScrollArea->viewport(), viewportCenter);
        m_previewLabel->setWhiteBalancePickerPosition(canvasCenter);
        m_previewLabel->setCursor(Qt::CrossCursor);
        showStatus(tr("White balance picker active. Wheel resizes the box; left-click samples neutral gray."));
    } else {
        m_previewLabel->setCursor(
            !m_scene ? Qt::ArrowCursor : Qt::OpenHandCursor);
    }
}

QPointF MainWindow::previewViewCenter() const
{
    const QSize contentSize = m_previewLabel->size();
    const QSize viewportSize = m_previewScrollArea->viewport()->size();
    if (contentSize.width() <= 0 || contentSize.height() <= 0) {
        return QPointF(0.5, 0.5);
    }
    return QPointF(
        (m_previewScrollArea->horizontalScrollBar()->value() + viewportSize.width() * 0.5)
            / contentSize.width(),
        (m_previewScrollArea->verticalScrollBar()->value() + viewportSize.height() * 0.5)
            / contentSize.height());
}

void MainWindow::updatePreviewDisplay(bool preserveViewport, const QPointF *viewCenter)
{
    if (!m_scene) {
        return;
    }

    const QSize viewportSize = m_previewScrollArea->viewport()->size();
    const QPointF center = viewCenter ? *viewCenter
        : preserveViewport ? previewViewCenter()
                           : QPointF(0.5, 0.5);
    const double oldCenterX = center.x();
    const double oldCenterY = center.y();

    const double zoom = static_cast<double>(m_previewZoomSlider->value()) / 100.0;

    const superccd::EditParams params = currentEditParams();
    m_previewLabel->setDisplayState(zoom, params);
    m_originalCanvas->setDisplayState(zoom, superccd::EditParams());
    m_previewLabel->setCursor(idlePreviewCursor());

    const int newHValue = static_cast<int>(
        oldCenterX * m_previewLabel->width() - viewportSize.width() * 0.5 + 0.5);
    const int newVValue = static_cast<int>(
        oldCenterY * m_previewLabel->height() - viewportSize.height() * 0.5 + 0.5);
    m_previewScrollArea->horizontalScrollBar()->setValue(std::max(0, newHValue));
    m_previewScrollArea->verticalScrollBar()->setValue(std::max(0, newVValue));
    syncOriginalScrollPosition();

    // The scopes rebuild a full image, so that is debounced: a continuous drag
    // coalesces into one rebuild per pause, while the canvas still updates live
    // above. Hidden scopes catch up when they are next shown.
    if (m_exposureToolsWindow->isVisible()) {
        m_exposureScopeTimer->start();
    } else {
        m_exposureScopeTimer->stop();
    }
}

void MainWindow::showStatus(const QString &message)
{
    m_statusLabel->setText(message);
    m_statusClearTimer->start(5000);
}

void MainWindow::applyWhiteBalancePickerSample()
{
    const QRect sampleRect = m_previewLabel->whiteBalancePickerSourceRect();
    double kelvin = 0.0;
    double tint = 0.0;
    if (!m_scene || !superccd::estimateNeutralWhiteBalance(*m_scene,
                                                          sampleRect.x(),
                                                          sampleRect.y(),
                                                          sampleRect.width(),
                                                          sampleRect.height(),
                                                          kelvin,
                                                          tint)) {
        showStatus(tr("The selected area could not be used for white balance."));
        return;
    }

    setTemperatureKelvin(std::clamp(static_cast<int>(std::lround(kelvin)),
                                    kMinimumKelvin, kMaximumKelvin));
    setDevelopValue(Develop::Tint, static_cast<int>(std::lround(tint)));
    markPresetModified();
    updatePreviewDisplay();

    showStatus(tr("White balance sampled: %1 K, tint %2.")
                   .arg(m_temperatureKelvin)
                   .arg(developControl(Develop::Tint).slider->value()));
}

QPointF MainWindow::previewCanvasPosition(
    QObject *watched,
    const QPointF &position) const
{
    // Both canvases have the same size, so their coordinates are interchangeable.
    if (watched == m_previewLabel || watched == m_originalCanvas) {
        return position;
    }
    if (watched == m_originalScrollArea->viewport()) {
        return m_originalCanvas->mapFrom(m_originalScrollArea->viewport(), position.toPoint());
    }
    return m_previewLabel->mapFrom(
        m_previewScrollArea->viewport(),
        position.toPoint());
}

void MainWindow::togglePreviewFitZoom(const QPointF &canvasPosition)
{
    if (!m_scene || m_scene->width <= 0 || m_scene->height <= 0) {
        return;
    }
    constexpr int kActualSize = 100;
    QWidget *viewport = m_previewScrollArea->viewport();
    if (m_previewZoomSlider->value() != kActualSize) {
        const QPointF scenePoint = m_previewLabel->scenePosition(canvasPosition);
        const QPoint pointer = m_previewLabel->mapTo(viewport, canvasPosition.toPoint());
        m_previewZoomSlider->setValue(kActualSize);
        m_previewScrollArea->horizontalScrollBar()->setValue(
            static_cast<int>(std::lround(scenePoint.x() - pointer.x())));
        m_previewScrollArea->verticalScrollBar()->setValue(
            static_cast<int>(std::lround(scenePoint.y() - pointer.y())));
        return;
    }
    fitPreviewToView();
}

bool MainWindow::hasCurrentPreview() const
{
    return m_fileList->currentItem() != nullptr
        && m_scene
        && listItemPath(m_fileList->currentItem()) == m_lastPreviewedInputPath;
}

void MainWindow::applyParameterSettings(const ConversionSettings &settings)
{
    const bool oldStartSignals = m_rTransitionStartSlider->blockSignals(true);
    const bool oldDelaySignals = m_rTransitionDelaySlider->blockSignals(true);
    const bool oldSmoothnessSignals = m_rTransitionSmoothnessSlider->blockSignals(true);
    const bool oldLumaNRSignals = m_rLumaNoiseReductionSlider->blockSignals(true);
    const bool oldChromaNRSignals = m_chromaNoiseReductionSlider->blockSignals(true);
    const bool oldChromaNRSpinSignals = m_chromaNoiseReductionSpinBox->blockSignals(true);
    const bool oldSceneLumaNRSignals = m_lumaNoiseReductionSlider->blockSignals(true);
    const bool oldSceneLumaNRSpinSignals = m_lumaNoiseReductionSpinBox->blockSignals(true);
    const bool oldStartSpinSignals = m_rTransitionStartSpinBox->blockSignals(true);
    const bool oldDelaySpinSignals = m_rTransitionDelaySpinBox->blockSignals(true);
    const bool oldSmoothnessSpinSignals =
        m_rTransitionSmoothnessSpinBox->blockSignals(true);
    const bool oldLumaNRSpinSignals =
        m_rLumaNoiseReductionSpinBox->blockSignals(true);
    const bool oldCorrectionSignals =
        m_correctPreviewOutliersCheckBox->blockSignals(true);
    // Map the actual start (0..1) back to the slider position so the
    // non-linear control is reflected when loading saved settings.
    const int startValue = sliderFromMergeStart(settings.rTransitionStart);
    const int delayValue =
        std::clamp(static_cast<int>(settings.rTransitionDelay * 100.0 + 0.5),
                   1,  // minimum 1: never collapse the merge window
                   100);
    const int smoothnessValue =
        std::clamp(static_cast<int>(settings.rTransitionSmoothness * 100.0 + 0.5),
                   0,
                   100);
    const int lumaNRValue =
        std::clamp(static_cast<int>(settings.rLumaNoiseReduction * 100.0 + 0.5),
                   0,
                   100);
    m_rTransitionStartSlider->setValue(startValue);
    m_rTransitionStartSpinBox->setValue(startValue);
    m_rTransitionDelaySlider->setValue(delayValue);
    m_rTransitionDelaySpinBox->setValue(delayValue);
    m_rTransitionSmoothnessSlider->setValue(smoothnessValue);
    m_rTransitionSmoothnessSpinBox->setValue(smoothnessValue);
    m_rLumaNoiseReductionSlider->setValue(lumaNRValue);
    m_rLumaNoiseReductionSpinBox->setValue(lumaNRValue);
    const int chromaNRValue =
        std::clamp(static_cast<int>(settings.chromaNoiseReduction * 100.0 + 0.5), 0, 100);
    m_chromaNoiseReductionSlider->setValue(chromaNRValue);
    m_chromaNoiseReductionSpinBox->setValue(chromaNRValue);
    const int sceneLumaNRValue =
        std::clamp(static_cast<int>(settings.lumaNoiseReduction * 100.0 + 0.5), 0, 100);
    m_lumaNoiseReductionSlider->setValue(sceneLumaNRValue);
    m_lumaNoiseReductionSpinBox->setValue(sceneLumaNRValue);
    m_correctPreviewOutliersCheckBox->setChecked(
        settings.correctPreviewOutliers);
    {
        const QSignalBlocker blocker(m_removeDefectsCheckBox);
        m_removeDefectsCheckBox->setChecked(settings.removeDefects);
    }
    m_rTransitionStartSlider->blockSignals(oldStartSignals);
    m_rTransitionDelaySlider->blockSignals(oldDelaySignals);
    m_rTransitionSmoothnessSlider->blockSignals(oldSmoothnessSignals);
    m_rLumaNoiseReductionSlider->blockSignals(oldLumaNRSignals);
    m_chromaNoiseReductionSlider->blockSignals(oldChromaNRSignals);
    m_chromaNoiseReductionSpinBox->blockSignals(oldChromaNRSpinSignals);
    m_lumaNoiseReductionSlider->blockSignals(oldSceneLumaNRSignals);
    m_lumaNoiseReductionSpinBox->blockSignals(oldSceneLumaNRSpinSignals);
    m_rTransitionStartSpinBox->blockSignals(oldStartSpinSignals);
    m_rTransitionDelaySpinBox->blockSignals(oldDelaySpinSignals);
    m_rTransitionSmoothnessSpinBox->blockSignals(oldSmoothnessSpinSignals);
    m_rLumaNoiseReductionSpinBox->blockSignals(oldLumaNRSpinSignals);
    m_correctPreviewOutliersCheckBox->blockSignals(oldCorrectionSignals);
}

void MainWindow::refreshPresetCombo()
{
    const QSignalBlocker blocker(m_presetCombo);
    m_presetCombo->clear();
    const QStringList presets = m_presetManager->availablePresets();
    for (const QString &name : presets) {
        m_presetCombo->addItem(name);
    }
}

void MainWindow::markPresetModified()
{
    if (m_presetComboGuard) {
        return;
    }
    
    const QJsonObject current = collectCurrentStateAsJson();
    const bool modified = (current != m_loadedPresetData);
    
    // Always update the asterisk based on whether current differs from loaded preset
    m_presetModified = modified;
    const int index = m_presetCombo->currentIndex();
    if (index >= 0) {
        QString text = m_presetCombo->itemText(index);
        if (modified && !text.endsWith(QStringLiteral(" *"))) {
            m_presetCombo->setItemText(index, text + QStringLiteral(" *"));
        } else if (!modified && text.endsWith(QStringLiteral(" *"))) {
            text.chop(2);
            m_presetCombo->setItemText(index, text);
        }
    }
    
    // Auto-save per-image settings whenever any value changes
    saveImageSettingsForCurrentFile();
}

void MainWindow::loadPreset(const QString &name)
{
    // Clear asterisks from all presets in the dropdown
    for (int i = 0; i < m_presetCombo->count(); ++i) {
        QString text = m_presetCombo->itemText(i);
        if (text.endsWith(QStringLiteral(" *"))) {
            text.chop(2);
            m_presetCombo->setItemText(i, text);
        }
    }
    
    const QJsonObject jsonData = m_presetManager->loadPreset(name);
    if (jsonData.isEmpty()) {
        // Fall back to factory defaults if preset is missing or invalid
        ConversionSettings defaults;
        defaults.exportMode = ExportMode::RawCfa6MP;
        defaults.rTransitionStart = kDefaultMergeStart;
        defaults.rTransitionDelay = kDefaultMergeWidth;
        defaults.rTransitionSmoothness = 0.5;
        defaults.rLumaNoiseReduction = 0.0;
        defaults.lumaNoiseReduction = 0.5;
        defaults.chromaNoiseReduction = 0.5;
        defaults.correctPreviewOutliers = false;
        applyParameterSettings(defaults);
        m_previewZoomSlider->setValue(kDefaultPreviewZoomSliderValue);
        for (const DevelopControl &control : m_developControls) {
            setDevelopValue(control.id, control.defaultValue);
        }
        setTemperatureKelvin(0);
        {
            const QSignalBlocker reconstructBlocker(m_reconstructCheckBox);
            m_reconstructCheckBox->setChecked(true);
            const QSignalBlocker maskBlocker(m_sharpenMaskCombo);
            m_sharpenMaskCombo->setCurrentIndex(0);
        }
        updateSharpenControls();
        m_previewRotationCombo->setCurrentIndex(0);
        m_autoPreviewCheckBox->setChecked(kDefaultAutoPreview);
        m_previewMethodAmazeButton->setChecked(true);
        m_loadedPresetData = collectCurrentStateAsJson();
    } else {
        applyJsonPreset(jsonData);
        // As the controls hold it, so that a preset saved before a setting
        // existed does not count as changed.
        m_loadedPresetData = collectCurrentStateAsJson();
    }
    m_presetModified = false;
    
    // Manually trigger preview update since slider signals were blocked
    updatePreviewDisplay();
}

void MainWindow::applyJsonPreset(const QJsonObject &presetData)
{
    applyParameterSettings(conversionSettingsFromJson(presetData));

    // Develop settings saved by versions before 2.0 used different keys and
    // units, so they do not apply here and such files open with neutral values.
    for (const DevelopControl &control : m_developControls) {
        setDevelopValue(control.id,
                        presetData.value(QLatin1String(control.key)).toInt(control.defaultValue));
    }
    setTemperatureKelvin(presetData.value(QStringLiteral("developTemperatureKelvin")).toInt(0));
    const QSignalBlocker reconstructBlocker(m_reconstructCheckBox);
    m_reconstructCheckBox->setChecked(
        presetData.value(QStringLiteral("developReconstruct")).toBool(true));
    {
        const QSignalBlocker maskBlocker(m_sharpenMaskCombo);
        m_sharpenMaskCombo->setCurrentIndex(m_sharpenMaskCombo->findData(
            presetData.value(QStringLiteral("developSharpenGaussian")).toBool(false)));
    }
    updateSharpenControls();
}

void MainWindow::updateSharpenControls()
{
    // The radius belongs to the Gaussian mask; the classic one has none to set.
    const bool gaussian = m_sharpenMaskCombo->currentData().toBool();
    const DevelopControl &radius = developControl(Develop::SharpenRadius);
    radius.slider->setEnabled(!m_busy && gaussian);
    radius.spinBox->setEnabled(!m_busy && gaussian);
}

QJsonObject MainWindow::collectCurrentStateAsJson() const
{
    QJsonObject presetData;
    presetData[QStringLiteral("version")] = QString::fromLatin1(APP_VERSION_STRING);
    const ConversionSettings settings = currentSettings();
    presetData[QStringLiteral("rTransitionStart")] = settings.rTransitionStart;
    presetData[QStringLiteral("rTransitionDelay")] = settings.rTransitionDelay;
    presetData[QStringLiteral("rTransitionSmoothness")] = settings.rTransitionSmoothness;
    presetData[QStringLiteral("rLumaNoiseReduction")] = settings.rLumaNoiseReduction;
    presetData[QStringLiteral("chromaNoiseReduction")] = settings.chromaNoiseReduction;
    presetData[QStringLiteral("lumaNoiseReduction")] = settings.lumaNoiseReduction;
    presetData[QStringLiteral("removeDefects")] = settings.removeDefects;
    presetData[QStringLiteral("correctPreviewOutliers")] = settings.correctPreviewOutliers;
    for (const DevelopControl &control : m_developControls) {
        presetData[QLatin1String(control.key)] = control.slider->value();
    }
    presetData[QStringLiteral("developReconstruct")] = m_reconstructCheckBox->isChecked();
    presetData[QStringLiteral("developSharpenGaussian")] =
        m_sharpenMaskCombo->currentData().toBool();
    presetData[QStringLiteral("developTemperatureKelvin")] = m_temperatureKelvin;
    return presetData;
}

void MainWindow::loadImageSettingsForCurrentFile()
{
    if (!m_imageSettingsManager || !m_fileList->currentItem()) {
        return;
    }
    const QString inputPath = listItemPath(m_fileList->currentItem());
    if (inputPath.isEmpty()) {
        return;
    }
    ImageSettingsManager::removeLegacySettingsFile(QFileInfo(inputPath).absolutePath());

    // From here on, changes belong to this image. The state is taken after the
    // settings are applied, so that only a real change writes the sidecar.
    const auto rememberState = [this, &inputPath]() {
        m_savedImageState = collectCurrentStateAsJson();
        m_savedImageStatePath = inputPath;
    };

    const QJsonObject imageSettings = m_imageSettingsManager->loadImageSettings(inputPath);
    if (!imageSettings.isEmpty()) {
        m_presetComboGuard = true;
        applyJsonPreset(imageSettings);
        m_presetComboGuard = false;
        rememberState();
        // Shows the asterisk when the state differs from the selected preset.
        markPresetModified();
        return;
    }

    // No sidecar: start from the immutable Default preset, rather than
    // carrying over the controls of the previous image.
    QJsonObject initialPreset =
        m_presetManager->loadPreset(PresetManager::kDefaultPresetName);
    if (initialPreset.isEmpty()) {
        const QStringList presets = m_presetManager->availablePresets();
        if (!presets.isEmpty()) {
            initialPreset = m_presetManager->loadPreset(presets.first());
        }
    }
    if (initialPreset.isEmpty()) {
        rememberState();
        return;
    }

    const int defaultPresetIndex =
        m_presetCombo->findText(PresetManager::kDefaultPresetName);
    if (defaultPresetIndex >= 0) {
        const QSignalBlocker blocker(m_presetCombo);
        m_presetCombo->setCurrentIndex(defaultPresetIndex);
    }

    m_presetComboGuard = true;
    applyJsonPreset(initialPreset);
    m_presetComboGuard = false;

    // Capture the current state after applying the preset (not the raw JSON from file)
    // This accounts for slider conversions and floating-point precision differences
    m_loadedPresetData = collectCurrentStateAsJson();
    rememberState();

    // Update the asterisk display (should remove it since we just loaded a preset)
    markPresetModified();
}

void MainWindow::saveImageSettingsForCurrentFile()
{
    if (!m_imageSettingsManager || !m_fileList->currentItem()) {
        return;
    }
    QListWidgetItem *item = m_fileList->currentItem();
    const QString inputPath = listItemPath(item);
    // Changes that arrive before the settings of this image are loaded belong
    // to the image shown before.
    if (inputPath.isEmpty() || inputPath != m_savedImageStatePath) {
        return;
    }
    const QJsonObject state = collectCurrentStateAsJson();
    if (state == m_savedImageState) {
        return;
    }
    if (m_imageSettingsManager->saveImageSettings(inputPath, state)) {
        m_savedImageState = state;
        m_sidecarWriteFailed = false;
        updateDevelopBadge(item);
    } else if (!m_sidecarWriteFailed) {
        // Said once, not on every slider step.
        m_sidecarWriteFailed = true;
        showStatus(tr("The develop settings could not be saved to %1.")
                       .arg(QDir::toNativeSeparators(ImageSettingsManager::sidecarPath(inputPath))));
    }
}

void MainWindow::updateDevelopBadge(QListWidgetItem *item)
{
    QWidget *row = item ? m_fileList->itemWidget(item) : nullptr;
    QLabel *badge = row ? row->findChild<QLabel *>(QStringLiteral("developBadge")) : nullptr;
    if (!badge) {
        return;
    }
    const QString path = listItemPath(item);
    const bool hasSettings = m_imageSettingsManager->hasImageSettings(path);
    if (item->data(kItemDevelopSettingsRole).toBool() != hasSettings) {
        item->setData(kItemDevelopSettingsRole, hasSettings);
    }
    badge->setVisible(hasSettings);
    badge->setToolTip(hasSettings
                          ? tr("Has develop settings of its own (%1).")
                                .arg(QFileInfo(ImageSettingsManager::sidecarPath(path)).fileName())
                          : QString());
}

void MainWindow::removeDevelopSettings(const QString &path)
{
    if (!m_imageSettingsManager->removeImageSettings(path)) {
        showStatus(tr("The develop settings of %1 could not be removed.")
                       .arg(QFileInfo(path).fileName()));
        return;
    }
    // The list shows the preview of the camera again; the stored snapshot is
    // out of date now and is replaced by it.
    m_snapshotPath.clear();
    m_library.removeDeveloped(path);
    const PreviewLibrary::Entry entry = listEntryForFile(path, nullptr);
    for (int row = 0; row < m_fileList->count(); ++row) {
        if (listItemPath(m_fileList->item(row)) == path) {
            updateDevelopBadge(m_fileList->item(row));
            setItemThumbnail(m_fileList->item(row), entry.preview);
        }
    }
    // The selected image goes back to the Default preset.
    if (m_fileList->currentItem() && listItemPath(m_fileList->currentItem()) == path) {
        loadImageSettingsForCurrentFile();
        queueAutoPreview();
        updatePreviewDisplay();
    }
    showStatus(tr("Develop settings of %1 removed.").arg(QFileInfo(path).fileName()));
}

void MainWindow::onPresetSelected(int index)
{
    if (index < 0 || m_presetComboGuard) {
        return;
    }
    QString presetName = m_presetCombo->itemText(index);
    // Remove the asterisk if present
    if (presetName.endsWith(QStringLiteral(" *"))) {
        presetName.chop(2);
        m_presetCombo->setItemText(index, presetName);
    }
    loadPreset(presetName);

    // Persist the selected preset values as this image's saved settings.
    // Signals were blocked during loadPreset(), so the normal auto-save
    // path through markPresetModified() was not triggered.
    saveImageSettingsForCurrentFile();

    // Noise reduction and the merge settings live in the scene, which the
    // develop sliders reuse, so the preset needs a new preview to show them.
    queueAutoPreview();

    showStatus(tr("Preset '%1' applied.").arg(presetName));
}

void MainWindow::onResetPresetClicked()
{
    const int index = m_presetCombo->currentIndex();
    if (index >= 0) {
        onPresetSelected(index);
    }
}

void MainWindow::onSavePresetClicked()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Save Preset"),
                                               tr("Preset name:"),
                                               QLineEdit::Normal, QString(), &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }

    const QString trimmedName = name.trimmed();

    if (PresetManager::isDefaultPreset(trimmedName)) {
        QMessageBox::warning(this, tr("Cannot Overwrite"),
                             tr("The 'Default' preset cannot be overwritten."));
        return;
    }

    if (m_presetManager->presetExists(trimmedName)) {
        const QMessageBox::StandardButton reply = QMessageBox::question(
            this, tr("Overwrite Preset"),
            tr("A preset named '%1' already exists. Do you want to overwrite it?").arg(trimmedName),
            QMessageBox::Yes | QMessageBox::No);
        if (reply != QMessageBox::Yes) {
            return;
        }
    }

    const QJsonObject jsonData = collectCurrentStateAsJson();
    if (!m_presetManager->savePreset(trimmedName, jsonData)) {
        QMessageBox::critical(this, tr("Save Failed"),
                              tr("Failed to save preset '%1'.").arg(trimmedName));
        return;
    }

    refreshPresetCombo();
    const int newIndex = m_presetCombo->findText(trimmedName);
    if (newIndex >= 0) {
        const QSignalBlocker blocker(m_presetCombo);
        m_presetCombo->setCurrentIndex(newIndex);
    }
    
    // Update the loaded preset data and clear modified flag
    m_loadedPresetData = jsonData;
    m_presetModified = false;
    
    showStatus(tr("Preset '%1' saved.").arg(trimmedName));
}

void MainWindow::queueAutoPreview()
{
    // The merge controls all come through here, and their changes have to reach the
    // per-image settings like the develop sliders do.
    markPresetModified();
    if (m_busy || !m_autoPreviewCheckBox->isChecked()) {
        return;
    }
    if (!m_fileList->currentItem()) {
        return;
    }
    m_autoPreviewTimer->start();
}

void MainWindow::onAutoPreviewTimer()
{
    if (m_busy || !m_autoPreviewCheckBox->isChecked()) {
        return;
    }
    onUpdatePreview();
}

MainWindow::DevelopControl &MainWindow::developControl(Develop id)
{
    return m_developControls[static_cast<size_t>(id)];
}

const MainWindow::DevelopControl &MainWindow::developControl(Develop id) const
{
    return m_developControls[static_cast<size_t>(id)];
}

void MainWindow::addDevelopControl(Develop id,
                                   const char *key,
                                   const QString &label,
                                   const QString &toolTip,
                                   int minimum,
                                   int maximum,
                                   int defaultValue,
                                   double scale,
                                   int decimals,
                                   QVBoxLayout *layout)
{
    DevelopControl &control = developControl(id);
    control.id = id;
    control.key = key;
    control.defaultValue = defaultValue;
    control.scale = scale;
    control.slider = new QSlider(Qt::Horizontal, this);
    control.spinBox = new QDoubleSpinBox(this);

    QSlider *slider = control.slider;
    QDoubleSpinBox *spinBox = control.spinBox;
    slider->setRange(minimum, maximum);
    slider->setValue(defaultValue);
    slider->setToolTip(toolTip);
    spinBox->setDecimals(decimals);
    spinBox->setRange(minimum / scale, maximum / scale);
    spinBox->setSingleStep(1.0 / scale);
    spinBox->setValue(defaultValue / scale);
    spinBox->setToolTip(toolTip);
    // A dot is always the decimal separator, whatever the system locale.
    spinBox->setLocale(QLocale::C);
    spinBox->setGroupSeparatorShown(false);

    QHBoxLayout *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(4);
    QLabel *rowLabel = new QLabel(label, this);
    rowLabel->setMinimumWidth(90);
    row->addWidget(rowLabel);
    row->addWidget(slider, 1);
    row->addWidget(spinBox, 0);
    layout->addLayout(row);

    connect(slider, &QSlider::valueChanged, this, [this, slider, spinBox, scale](int value) {
        const QSignalBlocker blocker(spinBox);
        spinBox->setValue(value / scale);
        onDevelopChanged();
        Q_UNUSED(slider);
    });
    connect(spinBox, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [slider, scale](double value) {
        slider->setValue(static_cast<int>(std::lround(value * scale)));
    });
}

void MainWindow::setDevelopValue(Develop id, int value)
{
    DevelopControl &control = developControl(id);
    const QSignalBlocker sliderBlocker(control.slider);
    const QSignalBlocker spinBoxBlocker(control.spinBox);
    control.slider->setValue(value);
    control.spinBox->setValue(control.slider->value() / control.scale);
}

double MainWindow::developValue(Develop id) const
{
    const DevelopControl &control = developControl(id);
    return control.slider->value() / control.scale;
}

superccd::EditParams MainWindow::currentEditParams() const
{
    superccd::EditParams params;
    params.exposureEv = developValue(Develop::Exposure);
    params.contrast = developValue(Develop::Contrast);
    params.highlights = developValue(Develop::Highlights);
    params.shadows = developValue(Develop::Shadows);
    params.whites = developValue(Develop::Whites);
    params.blacks = developValue(Develop::Blacks);
    params.gamma = developValue(Develop::Gamma);
    params.kelvin = m_temperatureKelvin;
    params.tint = developValue(Develop::Tint);
    params.vibrance = developValue(Develop::Vibrance);
    params.saturation = developValue(Develop::Saturation);
    params.sharpenAmount = developValue(Develop::SharpenAmount);
    params.sharpenGaussian = m_sharpenMaskCombo->currentData().toBool();
    params.sharpenRadius = developValue(Develop::SharpenRadius);
    params.reconstructHighlights = m_reconstructCheckBox->isChecked();
    params.reconstructThreshold = developValue(Develop::ReconstructThreshold);
    params.reconstructNeutralize = developValue(Develop::ReconstructNeutralize);
    return params;
}

void MainWindow::setTemperatureKelvin(int kelvin)
{
    m_temperatureKelvin = kelvin;
    // As shot shows the camera's own value, read from the current photo.
    int shown = kelvin;
    if (shown <= 0) {
        shown = m_scene
            ? static_cast<int>(std::lround(superccd::solveWhiteBalance(*m_scene, 0.0, 0.0).kelvin))
            : 5500;
    }
    const QSignalBlocker sliderBlocker(m_temperatureSlider);
    const QSignalBlocker spinBoxBlocker(m_temperatureSpinBox);
    m_temperatureSlider->setValue(sliderFromKelvin(shown));
    m_temperatureSpinBox->setValue(shown);
}

ConversionSettings MainWindow::currentSettings() const
{
    ConversionSettings settings;
    settings.exportMode = ExportMode::RawCfa6MP;
    settings.previewMethod = currentPreviewMethod();
    settings.rTransitionStart = mergeStartFromSlider(m_rTransitionStartSlider->value());
    settings.rTransitionDelay = static_cast<double>(m_rTransitionDelaySlider->value()) / 100.0;
    settings.rTransitionSmoothness = static_cast<double>(m_rTransitionSmoothnessSlider->value()) / 100.0;
    settings.rLumaNoiseReduction = static_cast<double>(m_rLumaNoiseReductionSlider->value()) / 100.0;
    settings.chromaNoiseReduction = static_cast<double>(m_chromaNoiseReductionSlider->value()) / 100.0;
    settings.lumaNoiseReduction = static_cast<double>(m_lumaNoiseReductionSlider->value()) / 100.0;
    settings.removeDefects = m_removeDefectsCheckBox->isChecked();
    settings.previewRotation = m_previewRotationCombo->currentData().toInt();
    settings.linearChromaSuppression = 1.0;
    settings.correctPreviewOutliers =
        m_correctPreviewOutliersCheckBox->isChecked();
    settings.exportPlaneImages = m_exportPlaneImagesCheckBox->isChecked();
    return settings;
}

PreviewMethod MainWindow::currentPreviewMethod() const
{
    const int id = m_previewMethodGroup->checkedId();
    if (id == static_cast<int>(PreviewMethod::AmazeDebayer)) {
        return PreviewMethod::AmazeDebayer;
    }
    return PreviewMethod::Reconstruction;
}

void MainWindow::onPreviewMethodChanged()
{
    m_whiteBalancePickerButton->setChecked(false);
    m_lastPreviewedInputPath.clear();
    updateControls(false);
    queueAutoPreview();
    
    // Rebuild the preview image from the raw data using the new method
    if (hasCurrentPreview()) {
        onUpdatePreview();
    }
}
