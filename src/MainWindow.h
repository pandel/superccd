#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QString>
#include <QJsonObject>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QPointer>
#include <QThread>
#include <QSet>
#include <QStringList>

#include <array>
#include <atomic>

class QListView;
class QListWidget;
class QMenu;
class QStackedWidget;
class ThumbnailTileDelegate;
class QListWidgetItem;
class QLineEdit;
class QRadioButton;
class QProgressBar;
class QPushButton;
class QLabel;
class QTimer;
class QSlider;
class QScrollArea;
class QCheckBox;
class QComboBox;
class QButtonGroup;
class QCloseEvent;
class QVBoxLayout;
class QGridLayout;
class QWidget;
class QSpinBox;
class QDoubleSpinBox;
class QAction;
class QFileSystemWatcher;
class QSplitter;
class PreviewCanvas;
class TransitionCurveWidget;
class CatalogPanel;
class ExposureToolsWindow;
class FolderPanel;
class ImagePropertiesWindow;
class ManualWindow;
class PresetManager;
class ImageSettingsManager;

#include "SuperCCDProcessor.h"
#include "PreviewImageProcessing.h"
#include "ImageCatalog.h"
#include "PreviewLibrary.h"

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private slots:
    void onAddFiles();
    void onRemoveSelectedFiles();
    void onRemoveAllFiles();
    void onSelectOutputFolder();
    void onConvertCurrent();
    void onConvertAll();
    void onExportRaf(bool allFiles);
    void onUpdatePreview();
    void onExportPreview();
    void onPreviewZoomChanged(int value);
    void onWhiteBalancePickerToggled(bool enabled);
    void onPreviewMethodChanged();
    PreviewMethod currentPreviewMethod() const;
    void onDevelopChanged();
    void onPresetSelected(int index);
    void onSavePresetClicked();
    void onResetPresetClicked();
    void onAutoPreviewTimer();
    void showPreviewWindow();
    void onShowExposureToolsToggled(bool enabled);

private:
    // Unified: folders and images, preview, and settings share one window.
    // Classic: the preview and the exposure tools are windows of their own.
    enum class LayoutMode { Unified, Classic };
    // The reference is the image at neutral develop settings, or the camera
    // JPEG that lies next to the raw file.
    enum class CompareMode { Off, SideBySide, Split, JpegSideBySide, JpegSplit };
    // What the middle of the window shows: the preview of the selected image,
    // or the images of the list as tiles.
    enum class CenterView { Preview, Grid };
    void setCenterView(CenterView view);
    void setGridTileSize(int size);
    // Sets the zoom at which the whole image fits the preview area.
    void fitPreviewToView();
    // Shows or hides the columns beside the preview in the single-window layout.
    void setSidePanelsVisible(bool left, bool right);

    void createViewMenu();
    void applyLayoutMode(LayoutMode mode);
    void saveLayoutState();
    void setCompareMode(CompareMode mode);
    // Loads the camera JPEG of the previewed file for the JPEG comparisons
    // and hands it to the canvases, or takes it away again.
    void updateCompareReference();
    // Loads the camera JPEG of a raw file on a worker thread. It is asked for
    // when an image is selected, so it is at hand when the image is shown.
    void requestReferenceJpeg(const QString &rawPath, int rotation);
    void onReferenceJpegLoaded(const QString &rawPath, int rotation, const QImage &image,
                               bool embedded);
    // Develops the neighbor of the selected image in the direction of browsing
    // while nothing else is going on, so that it is shown at once when the
    // user moves on.
    void startPrefetch();
    void onPrefetchFinished();
    // Makes a running prefetch end early, for work that needs the processor.
    void cancelPrefetch();
    // The settings an image is developed with when it is selected: those of
    // its sidecar or of the Default preset. False when they cannot be told.
    bool settingsForListItem(const QListWidgetItem *item, ConversionSettings &settings) const;
    // The preview is rendered on a worker thread, so the window stays usable.
    // A request made while a render runs starts when that one ends; the
    // running render then skips its noise reduction to get out of the way.
    void startPreviewRender();
    // Shows a scene delivered by the worker, keeping zoom and view in place.
    void showRenderedScene(superccd::SceneImagePtr scene, const QString &inputPath);
    void onRenderStage(const QString &inputPath, superccd::SceneImagePtr scene);
    void onRenderFinished(const QString &inputPath, superccd::SceneImagePtr scene,
                          const QString &error);
    void waitForRender();
    // The scopes are fed from an 8-bit rendering of the whole scene, made on
    // a worker thread.
    void onScopeImageReady(superccd::SceneImagePtr scene, const superccd::EditParams &params,
                           const QImage &image);
    // Shows or hides the mark of a list entry whose image has develop
    // settings of its own (a sidecar file).
    void updateDevelopBadge(QListWidgetItem *item);
    void removeDevelopSettings(const QString &path);

    // The preview library (PreviewLibrary.h). The window opens the library
    // used last, or asks where to create the first one.
    void startSession();
    bool openLibrary(const QString &folder);
    void chooseNewLibrary();
    void chooseExistingLibrary();
    void rebuildLibraryMenu();
    // Reads what the list shows for a file: from the library when it knows
    // the file, otherwise from the raw file, which is then added to the library.
    PreviewLibrary::Entry listEntryForFile(const QString &file, QString *problems);
    // Stores a snapshot of the developed image shown, if it has develop
    // settings of its own, and puts it on its list entry.
    void storeDevelopedPreview();
    void setItemThumbnail(QListWidgetItem *item, const QImage &thumbnail);
    // Shows the stored preview of an image until its scene is rendered.
    void showLibraryPlaceholder(const QString &path);
    // Lists the images the folder held before and no longer does, as far as
    // the library has their preview. They are marked in the grid and left
    // out of the list on the left and of every operation.
    void refreshMissingImages();
    // With "Other files" on, the grid also shows the files of the folder that
    // are not raw files, marked with a lock: they can be looked at, but are
    // not in the list on the left, not in the catalog, and not worked on.
    void refreshOtherFiles();
    QStringList otherFilesInFolder(const QString &folder) const;
    void checkLibrary();

    // The catalog of the open library (ImageCatalog.h): what the search runs
    // on, and what the panel beside the image grid edits.
    void updateCatalogPanel();
    // Puts rating, label and key of the catalog record on a list entry.
    void applyCatalogRecord(QListWidgetItem *item);
    void scheduleCatalogFlush();
    // Lists the images of all folders that match the query, in the grid.
    void runSearch(const QString &query);
    void endSearch();
    // Shows every image of the catalog in the grid, within reach or not. The
    // tiles get their pictures while they are in or near the visible part of
    // the grid and give them up again further away, so the size of the
    // catalog does not matter.
    void showCatalog();
    void populateCatalogView(int generation, const QList<ImageCatalog::Record> &records,
                             const QList<bool> &withinReach);
    // Loads the pictures of the tiles around the visible ones and drops the others.
    void updateTileWindow();
    void onTileLoaded(int generation, int row, const QString &key, const QImage &thumbnail,
                      int rotation, bool found);
    // Records every image below a folder in the catalog, without listing it.
    void catalogFolderTree();
    QListWidgetItem *addMissingImageToList(const ImageCatalog::Record &record);
    // Looks at the folder of the image list again: lists new files once they
    // are completely written and drops files that are gone.
    void rescanFolder();
    // Copies the scroll position of the edited view to the original view.
    void syncOriginalScrollPosition();
    // Adds a file to the list unless it is already there.
    // With an entry at hand (read by the list loader) the file is not read again.
    bool addFileToList(const QString &file, const PreviewLibrary::Entry *loaded = nullptr,
                       const QString &problems = QString());
    // Fills the image list on a worker thread, which reads the preview and the
    // shooting data of each file from the library or from the raw file, while
    // a progress bar shows how far it is. A new call replaces a running one.
    void startListLoad(const QStringList &files);
    void cancelListLoad();
    void onListFileLoaded(int generation, const QString &file,
                          const PreviewLibrary::Entry &entry, bool known,
                          const QString &problems);
    void finishListLoad();
    // The keywords and ISO values of the catalog, for the catalog panel.
    void refreshCatalogChoices();
    void loadFolder(const QString &folder);
    Qt::CursorShape idlePreviewCursor() const;
    // Context menu of an image, in the list or in the preview.
    void showImageContextMenu(const QString &path, const QPoint &globalPosition);
    void showImageProperties(const QString &path);
    void clearPreviewForEmptyList();
    enum class Develop {
        Exposure,
        Contrast,
        Highlights,
        Shadows,
        Whites,
        Blacks,
        Gamma,
        Tint,
        Vibrance,
        Saturation,
        SharpenAmount,
        SharpenRadius,
        ReconstructThreshold,
        ReconstructNeutralize,
        Count
    };

    // One develop slider with its spin box. The slider holds an integer, and
    // scale converts it to the value shown and used.
    struct DevelopControl {
        Develop id = Develop::Exposure;
        const char *key = nullptr; // JSON key in presets and per-image settings
        int defaultValue = 0;
        double scale = 1.0;
        QSlider *slider = nullptr;
        QDoubleSpinBox *spinBox = nullptr;
    };

    DevelopControl &developControl(Develop id);
    const DevelopControl &developControl(Develop id) const;
    void addDevelopControl(Develop id,
                           const char *key,
                           const QString &label,
                           const QString &toolTip,
                           int minimum,
                           int maximum,
                           int defaultValue,
                           double scale,
                           int decimals,
                           QVBoxLayout *layout);
    void setDevelopValue(Develop id, int value);
    double developValue(Develop id) const;
    superccd::EditParams currentEditParams() const;
    void setTemperatureKelvin(int kelvin);
    void setCurrentScene(superccd::SceneImagePtr scene, const QString &inputPath);

    void updateControls(bool busy);
    // viewCenter, as returned by previewViewCenter(), places the view when
    // the canvas has been resized since it was taken.
    void updatePreviewDisplay(bool preserveViewport = true, const QPointF *viewCenter = nullptr);
    // Center of the visible area as a fraction of the canvas size.
    QPointF previewViewCenter() const;
    void showStatus(const QString &message);
    QRect currentPreviewVisibleRect() const;
    void pushExposureToolsFromCache();
    ConversionSettings currentSettings() const;
    void applyParameterSettings(const ConversionSettings &settings);
    void loadPreset(const QString &name);
    QJsonObject collectCurrentStateAsJson() const;
    void applyJsonPreset(const QJsonObject &data);
    void refreshPresetCombo();
    void markPresetModified();
    void queueAutoPreview();
    void applyWhiteBalancePickerSample();
    QPointF previewCanvasPosition(QObject *watched, const QPointF &position) const;
    // Switches the preview between fitting the window and 100%, which keeps
    // the point at canvasPosition under the pointer.
    void togglePreviewFitZoom(const QPointF &canvasPosition);
    bool hasCurrentPreview() const;
    bool convertOneFile(const QString &inputPath,
                        const QString &outputFolder,
                        const ConversionSettings &settings,
                        QString &error,
                        QString *outputPath = nullptr);
    // Where the files made from an image go: the folder of the image when the
    // user asked for that, otherwise the output folder. Empty when none is set.
    QString outputFolderFor(const QString &inputPath) const;
    // Looks for RawTherapee again and enables what depends on it.
    void refreshRawTherapeeAvailability();
    void locateRawTherapee();
    void installRawTherapeeProfile();
    // Hands converted DNGs to RawTherapee if the user asked for it: one file opens
    // in its editor, several open as their folder in its file browser.
    void openConvertedInRawTherapee(const QStringList &dngPaths);
    void loadImageSettingsForCurrentFile();
    void saveImageSettingsForCurrentFile();

    QListWidget *m_fileList;
    QLineEdit *m_outputFolder;
    QPushButton *m_selectOutputFolderButton = nullptr;
    QCheckBox *m_outputInSourceFolderCheckBox = nullptr;
    QSlider *m_rTransitionStartSlider;
    QSlider *m_rTransitionDelaySlider;
    QSlider *m_rTransitionSmoothnessSlider;
    QSlider *m_rLumaNoiseReductionSlider;
    QSlider *m_chromaNoiseReductionSlider;
    QSlider *m_previewZoomSlider;
    QPushButton *m_whiteBalancePickerButton;
    QComboBox *m_previewRotationCombo;
    QWidget *m_previewMethodRow;
    QRadioButton *m_previewMethodReconstructionButton;
    QRadioButton *m_previewMethodAmazeButton;
    QButtonGroup *m_previewMethodGroup;
    QCheckBox *m_correctPreviewOutliersCheckBox;
    QCheckBox *m_autoPreviewCheckBox;
    QCheckBox *m_showExposureToolsCheckBox;
    ExposureToolsWindow *m_exposureToolsWindow;
    ImagePropertiesWindow *m_propertiesWindow = nullptr;
    ManualWindow *m_manualWindow = nullptr;
    QWidget *m_previewWindow;
    QScrollArea *m_previewScrollArea;
    QScrollArea *m_settingsScrollArea = nullptr;
    PreviewCanvas *m_previewLabel;
    QPushButton *m_showPreviewButton;
    QPushButton *m_showExposureToolsButton = nullptr;
    LayoutMode m_layoutMode = LayoutMode::Classic;
    bool m_layoutApplied = false;
    CompareMode m_compareMode = CompareMode::Off;
    QSplitter *m_mainSplitter = nullptr;
    QGridLayout *m_fileButtonsLayout = nullptr;
    QGridLayout *m_convertButtonsLayout = nullptr;
    QList<QWidget *> m_fileButtons;
    QList<QWidget *> m_convertButtons;
    QSplitter *m_leftSplitter = nullptr;
    QSplitter *m_rightSplitter = nullptr;
    QWidget *m_previewPanel = nullptr;
    QWidget *m_originalPane = nullptr;
    QLabel *m_editedPaneLabel = nullptr;
    QScrollArea *m_originalScrollArea = nullptr;
    PreviewCanvas *m_originalCanvas = nullptr;
    QComboBox *m_compareCombo = nullptr;
    FolderPanel *m_folderPanel = nullptr;
    QStringList m_pendingFolderFiles;
    // The list loader: which load is current, how far it is, and how many
    // results wait to be taken up by this thread.
    std::atomic<int> m_listGeneration{0};
    std::atomic<int> m_listQueued{0};
    QPointer<QThread> m_listThread;
    QPointer<QThread> m_otherFilesThread;
    bool m_listLoading = false;
    int m_listTotal = 0;
    int m_listDone = 0;
    int m_listNew = 0; // Images that were not in the library yet
    QProgressBar *m_listProgress = nullptr;
    QAction *m_unifiedLayoutAction = nullptr;
    QAction *m_classicLayoutAction = nullptr;
    QList<QAction *> m_compareActions; // Indexed by CompareMode
    CenterView m_centerView = CenterView::Preview;
    QStackedWidget *m_centerStack = nullptr;
    // A second view of the image list, with its entries and selection.
    QListView *m_gridView = nullptr;
    ThumbnailTileDelegate *m_tileDelegate = nullptr;
    QPushButton *m_previewViewButton = nullptr;
    QPushButton *m_gridViewButton = nullptr;
    QWidget *m_compareControls = nullptr;
    QWidget *m_gridControls = nullptr;
    QComboBox *m_tileSizeCombo = nullptr;
    QAction *m_previewViewAction = nullptr;
    QAction *m_gridViewAction = nullptr;
    QWidget *m_zoomControls = nullptr;
    QSlider *m_barZoomSlider = nullptr;
    QLabel *m_barZoomLabel = nullptr;
    QPushButton *m_leftPanelButton = nullptr;
    QPushButton *m_rightPanelButton = nullptr;
    QAction *m_leftPanelAction = nullptr;
    QAction *m_rightPanelAction = nullptr;
    bool m_leftPanelVisible = true;
    bool m_rightPanelVisible = true;
    // Wheel movement not yet turned into a whole zoom step.
    double m_wheelZoomRemainder = 0.0;
    QLabel *m_originalPaneLabel = nullptr;
    // The camera JPEG shown as comparison reference, and what it was loaded for.
    // The camera JPEG loaded last, the raw file it belongs to and how it is turned.
    QImage m_referenceJpeg;
    QString m_referenceJpegRaw;
    int m_referenceJpegRotation = 0;
    bool m_referenceJpegEmbedded = false;
    QPointer<QThread> m_referenceThread;
    bool m_referenceLoading = false;
    QString m_referenceLoadingRaw;
    int m_referenceLoadingRotation = 0;
    // Asked for while another one was loading.
    QString m_referencePendingRaw;
    int m_referencePendingRotation = 0;
    // The folder the image list was filled from, watched for new files.
    QString m_listFolder;
    QFileSystemWatcher *m_folderWatcher = nullptr;
    QTimer *m_folderRescanTimer = nullptr;
    // Files of that folder already offered to the list; a file removed from the
    // list by hand is not added again.
    QSet<QString> m_knownFolderFiles;
    // New files and their size at the last look; a file is listed when its
    // size has stopped changing, so a copy in progress is not read half-written.
    QHash<QString, qint64> m_arrivingFileSizes;
    bool m_splitDragging = false;
    bool m_syncingScroll = false;
    QPushButton *m_previewButton;
    QPushButton *m_exportPreviewButton;
    QPushButton *m_convertCurrentButton;
    QPushButton *m_convertAllButton;
    QPushButton *m_exportRafButton;
    QPushButton *m_exportAllRafButton;
    QCheckBox *m_exportPlaneImagesCheckBox;
    QCheckBox *m_openInRawTherapeeCheckBox;
    bool m_rawTherapeeAvailable = false;
    QAction *m_installRawTherapeeProfileAction = nullptr;
    QComboBox *m_presetCombo;
    QPushButton *m_savePresetButton;
    QPushButton *m_resetPresetButton;
    PresetManager *m_presetManager;
    ImageSettingsManager *m_imageSettingsManager;
    bool m_presetComboGuard = false;
    bool m_presetModified = false;
    QJsonObject m_loadedPresetData;
    QLabel *m_statusLabel;
    QTimer *m_statusClearTimer;
    QTimer *m_autoPreviewTimer;
    // Coalesces the (relatively expensive) "build the adjusted 8-bit
    // image and push it to the exposure tools" path so it runs at most
    // once per ~75 ms while the user is dragging a preview slider.
    // Without this, every valueChanged tick runs the full
    // applyDisplayAdjustments() pipeline over the whole preview, which
    // is the dominant cost on the Raspberry Pi.
    QTimer *m_exposureScopeTimer;
    // What m_adjustedDisplayImage was rendered from, so the scopes can skip a
    // rebuild when only the scroll position or zoom changed.
    superccd::SceneImagePtr m_scopeScene;
    superccd::EditParams m_scopeParams;
    QSpinBox *m_rTransitionStartSpinBox;
    QSpinBox *m_rTransitionDelaySpinBox;
    QSpinBox *m_rTransitionSmoothnessSpinBox;
    QSpinBox *m_rLumaNoiseReductionSpinBox;
    QSpinBox *m_chromaNoiseReductionSpinBox;
    QSlider *m_lumaNoiseReductionSlider = nullptr;
    // F200EXR dead pixels: removal, and the camera's saved map.
    QCheckBox *m_removeDefectsCheckBox = nullptr;
    QPushButton *m_markDefectButton = nullptr;
    QPushButton *m_learnDefectsButton = nullptr;
    QPushButton *m_clearDefectsButton = nullptr;
    void markDefectAt(const QPointF &canvasPosition);
    void updateImageControls();
    QSpinBox *m_lumaNoiseReductionSpinBox = nullptr;
    TransitionCurveWidget *m_transitionCurveWidget;
    QSpinBox *m_previewZoomSpinBox;
    std::array<DevelopControl, static_cast<size_t>(Develop::Count)> m_developControls;
    QSlider *m_temperatureSlider = nullptr;
    QSpinBox *m_temperatureSpinBox = nullptr;
    QPushButton *m_temperatureAsShotButton = nullptr;
    int m_temperatureKelvin = 0; // 0 keeps the white balance as shot
    QCheckBox *m_reconstructCheckBox = nullptr;
    QComboBox *m_sharpenMaskCombo = nullptr;
    void updateSharpenControls();
    QString m_reconstructToolTip;
    superccd::SceneImagePtr m_scene;
    QImage m_adjustedDisplayImage;
    bool m_previewDragging = false;
    QPoint m_lastPreviewDragPos;
    QString m_lastPreviewedInputPath;
    // The file m_scene was rendered from, also after a settings change has
    // made that preview outdated.
    QString m_scenePath;
    bool m_busy = false;
    PreviewLibrary m_library;
    ImageCatalog m_catalog;
    CatalogPanel *m_catalogPanel = nullptr;
    // The right column: the settings, or the catalog panel beside the grid.
    QStackedWidget *m_rightColumn = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QTimer *m_catalogFlushTimer = nullptr;
    // True while the list shows search results instead of a folder.
    bool m_searchActive = false;
    QCheckBox *m_otherFilesCheckBox = nullptr;
    // The other files shown at the moment, to notice when they change.
    QStringList m_otherFilesShown;
    QString m_searchQuery;
    // The list holds the whole catalog (showCatalog), as a kind of search result.
    bool m_catalogView = false;
    QPointer<QThread> m_catalogThread;
    QPointer<QThread> m_tileThread;
    bool m_tilesLoading = false;
    QTimer *m_tileWindowTimer = nullptr;
    QList<ImageCatalog::Record> m_searchMissing;
    QMenu *m_libraryMenu = nullptr;
    // Sidecar the last snapshot of the developed image was stored for, so an
    // unchanged image is not stored again.
    QString m_snapshotPath;
    qint64 m_snapshotStamp = 0;
    SuperCCDProcessor m_processor;
    // m_processor keeps caches and is not thread safe: the render worker holds
    // this mutex while it uses it, and so does every other use.
    QMutex m_processorMutex;
    QPointer<QThread> m_renderThread;
    QPointer<QThread> m_scopeThread;
    bool m_scopeRendering = false;
    bool m_scopePending = false;
    // The develop state of the selected image as loaded or saved last, and
    // the image it belongs to: the sidecar is only written when it changes.
    QJsonObject m_savedImageState;
    QString m_savedImageStatePath;
    bool m_sidecarWriteFailed = false;
    bool m_rendering = false;
    QTimer *m_prefetchTimer = nullptr;
    QPointer<QThread> m_prefetchThread;
    bool m_prefetching = false;
    QString m_prefetchPath;
    std::atomic<bool> m_prefetchCancel{false};
    // +1 while the user moves down the list, -1 while moving up.
    int m_browseStep = 1;
    int m_browseRow = -1;
    bool m_renderPending = false;
    std::atomic<bool> m_renderSuperseded{false};
    // What the controls of the selected image apply to, kept for the time the
    // processor is busy rendering.
    SuperCCDProcessor::ControlRelevance m_controlRelevance;
    QString m_controlRelevancePath;
};

#endif // MAINWINDOW_H
