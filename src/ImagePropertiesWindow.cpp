#include "ImagePropertiesWindow.h"

#include "SuperCCDProcessor.h"

#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QScreen>
#include <QTreeWidget>
#include <QVBoxLayout>

ImagePropertiesWindow::ImagePropertiesWindow(QWidget *parent)
    : QWidget(parent, Qt::Window)
    , m_titleLabel(new QLabel(this))
    , m_tree(new QTreeWidget(this))
{
    setWindowTitle(tr("Image Properties"));
    // Sized relative to the screen, so it is usable on any monitor.
    const QScreen *targetScreen =
        parent && parent->screen() ? parent->screen() : QGuiApplication::primaryScreen();
    const QSize available = targetScreen->availableGeometry().size();
    resize(available.width() * 28 / 100, available.height() * 65 / 100);

    QFont titleFont = m_titleLabel->font();
    titleFont.setBold(true);
    m_titleLabel->setFont(titleFont);
    m_titleLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_tree->setColumnCount(2);
    m_tree->setHeaderLabels({tr("Property"), tr("Value")});
    m_tree->setAlternatingRowColors(true);
    m_tree->setRootIsDecorated(true);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setTextElideMode(Qt::ElideRight);
    m_tree->header()->setStretchLastSection(true);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(m_titleLabel);
    layout->addWidget(m_tree, 1);
}

void ImagePropertiesWindow::showFile(const QString &path)
{
    m_path = path;
    const QString fileName = QFileInfo(path).fileName();
    setWindowTitle(tr("Image Properties - %1").arg(fileName));
    m_titleLabel->setText(fileName);

    m_tree->clear();
    QFont groupFont = m_tree->font();
    groupFont.setBold(true);
    const QList<SuperCCDProcessor::ImagePropertyGroup> groups =
        SuperCCDProcessor::readImageProperties(path);
    for (const SuperCCDProcessor::ImagePropertyGroup &group : groups) {
        QTreeWidgetItem *groupItem = new QTreeWidgetItem(m_tree, {group.title});
        groupItem->setFont(0, groupFont);
        groupItem->setFirstColumnSpanned(true);
        for (const auto &property : group.items) {
            QTreeWidgetItem *item =
                new QTreeWidgetItem(groupItem, {property.first, property.second});
            // Long values are elided, so the tooltip carries the whole text.
            item->setToolTip(1, property.second);
        }
        // The exiftool groups are long; they open on demand.
        groupItem->setExpanded(!group.collapsed);
    }
    m_tree->resizeColumnToContents(0);
    m_tree->setColumnWidth(0, std::min(m_tree->columnWidth(0) + 12, width() * 45 / 100));
}
