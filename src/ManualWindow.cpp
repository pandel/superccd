#include "ManualWindow.h"

#include <QAbstractTextDocumentLayout>
#include <QDesktopServices>
#include <QFile>
#include <QGuiApplication>
#include <QListWidget>
#include <QScreen>
#include <QScrollBar>
#include <QSplitter>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTextFrame>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace {
const char kManualResource[] = ":/docs/MANUAL.md";
// Where links to other files of the project lead.
const char kProjectFilesUrl[] = "https://github.com/anibarro/superccd/blob/main/";
constexpr int kDeepestListedHeading = 3;

// The anchor a Markdown link uses for a heading: lower case, spaces as
// hyphens, punctuation dropped.
QString headingAnchor(const QString &heading)
{
    QString anchor;
    for (const QChar character : heading.toLower()) {
        if (character.isLetterOrNumber() || character == QLatin1Char('-')
            || character == QLatin1Char('_')) {
            anchor.append(character);
        } else if (character.isSpace()) {
            anchor.append(QLatin1Char('-'));
        }
    }
    return anchor;
}
}

ManualWindow::ManualWindow(QWidget *parent)
    : QWidget(parent, Qt::Window)
    , m_sections(new QListWidget(this))
    , m_browser(new QTextBrowser(this))
{
    setWindowTitle(tr("Manual"));
    // Sized relative to the screen, so it is usable on any monitor.
    const QScreen *targetScreen =
        parent && parent->screen() ? parent->screen() : QGuiApplication::primaryScreen();
    const QSize available = targetScreen->availableGeometry().size();
    resize(available.width() * 55 / 100, available.height() * 80 / 100);

    QFile file(QString::fromLatin1(kManualResource));
    if (file.open(QIODevice::ReadOnly)) {
        m_browser->setMarkdown(QString::fromUtf8(file.readAll()));
    } else {
        m_browser->setPlainText(tr("The manual could not be loaded."));
    }
    m_browser->document()->setDocumentMargin(16);
    m_browser->setOpenLinks(false);
    connect(m_browser, &QTextBrowser::anchorClicked, this, &ManualWindow::openLink);

    for (QTextBlock block = m_browser->document()->begin(); block.isValid();
         block = block.next()) {
        const int level = block.blockFormat().headingLevel();
        if (level <= 0) {
            continue;
        }
        const QString heading = block.text().trimmed();
        m_anchorBlocks.insert(headingAnchor(heading), block.blockNumber());
        if (level <= kDeepestListedHeading) {
            QListWidgetItem *item = new QListWidgetItem(
                QString((level - 1) * 3, QLatin1Char(' ')) + heading, m_sections);
            item->setData(Qt::UserRole, block.blockNumber());
            if (level <= 2) {
                QFont font = item->font();
                font.setBold(true);
                item->setFont(font);
            }
        }
    }
    connect(m_sections, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem *current, QListWidgetItem *) {
                if (current) {
                    scrollToBlock(current->data(Qt::UserRole).toInt());
                }
            });

    QSplitter *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(m_sections);
    splitter->addWidget(m_browser);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({width() * 28 / 100, width() * 72 / 100});

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(splitter);
}

void ManualWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateBottomSpace();
}

void ManualWindow::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    updateBottomSpace();
}

void ManualWindow::updateBottomSpace()
{
    // One window height, less the heading that stays in view.
    QTextFrame *root = m_browser->document()->rootFrame();
    QTextFrameFormat format = root->frameFormat();
    const qreal space = std::max(
        0, m_browser->viewport()->height() - 3 * m_browser->fontMetrics().height());
    if (format.bottomMargin() != space) {
        format.setBottomMargin(space);
        root->setFrameFormat(format);
    }
}

void ManualWindow::scrollToBlock(int blockNumber)
{
    const QTextBlock block = m_browser->document()->findBlockByNumber(blockNumber);
    if (!block.isValid()) {
        return;
    }
    const QRectF bounds = m_browser->document()->documentLayout()->blockBoundingRect(block);
    m_browser->verticalScrollBar()->setValue(static_cast<int>(bounds.top()));
}

void ManualWindow::openLink(const QUrl &url)
{
    // "#section" stays in the manual; other files of the project and web
    // links open in the browser.
    if (url.path().isEmpty() && url.scheme().isEmpty()) {
        const auto block = m_anchorBlocks.constFind(url.fragment());
        if (block != m_anchorBlocks.constEnd()) {
            scrollToBlock(block.value());
        }
        return;
    }
    if (url.isRelative()) {
        // The manual lies in docs/, so its relative links start there.
        QDesktopServices::openUrl(
            QUrl(QString::fromLatin1(kProjectFilesUrl) + QStringLiteral("docs/")).resolved(url));
        return;
    }
    QDesktopServices::openUrl(url);
}
