#include "CatalogPanel.h"

#include <QComboBox>
#include <QCompleter>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStringListModel>
#include <QFrame>
#include <QGroupBox>
#include <QVBoxLayout>

namespace {
// The plain keyword of a list entry; its text may carry a note.
constexpr int kKeywordRole = Qt::UserRole;

QString exposureText(const ImageCatalog::Record &record)
{
    QStringList parts;
    if (record.iso > 0) {
        parts.append(QStringLiteral("ISO %1").arg(record.iso));
    }
    if (record.shutter > 0.0) {
        parts.append(record.shutter >= 1.0
                         ? QStringLiteral("%1 s").arg(QString::number(record.shutter, 'g', 3))
                         : QStringLiteral("1/%1 s").arg(qRound(1.0 / record.shutter)));
    }
    if (record.aperture > 0.0) {
        parts.append(QStringLiteral("f/%1").arg(QString::number(record.aperture, 'f', 1)));
    }
    if (record.focalLength > 0.0) {
        parts.append(QStringLiteral("%1 mm").arg(QString::number(record.focalLength, 'g', 4)));
    }
    return parts.join(QStringLiteral("  "));
}

void addLabelChoices(QComboBox *combo)
{
    combo->addItem(CatalogPanel::tr("Red"), QStringLiteral("red"));
    combo->addItem(CatalogPanel::tr("Yellow"), QStringLiteral("yellow"));
    combo->addItem(CatalogPanel::tr("Green"), QStringLiteral("green"));
    combo->addItem(CatalogPanel::tr("Blue"), QStringLiteral("blue"));
    combo->addItem(CatalogPanel::tr("Purple"), QStringLiteral("purple"));
}
}

CatalogPanel::CatalogPanel(QWidget *parent)
    : QWidget(parent)
    , m_knownKeywords(new QStringListModel(this))
{
    const auto sectionTitle = [this](const QString &text) {
        QLabel *label = new QLabel(text, this);
        label->setStyleSheet(
            QStringLiteral("color: #b0b0b0; font-weight: bold; font-size: 10px;"));
        return label;
    };
    QFrame *divider = new QFrame(this);
    divider->setFrameShape(QFrame::HLine);
    divider->setFrameShadow(QFrame::Sunken);

    // The search takes the room it needs; the selection below gets the rest,
    // for the list of keywords.
    QGroupBox *group = new QGroupBox(tr("Catalog"), this);
    QVBoxLayout *groupLayout = new QVBoxLayout(group);
    groupLayout->addWidget(sectionTitle(tr("Search")));
    groupLayout->addWidget(createSearchPart());
    groupLayout->addWidget(divider);
    groupLayout->addWidget(sectionTitle(tr("Selected images")));
    groupLayout->addWidget(createImagePart(), 1);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(group);
    setRecords({}, 0);
}

QWidget *CatalogPanel::createImagePart()
{
    QWidget *tab = new QWidget(this);
    m_nameLabel = new QLabel(tab);
    m_infoLabel = new QLabel(tab);
    m_ratingCombo = new QComboBox(tab);
    m_labelCombo = new QComboBox(tab);
    m_keywordList = new QListWidget(tab);
    m_keywordEdit = new QLineEdit(tab);
    m_addButton = new QPushButton(tr("Add"), tab);
    m_removeButton = new QPushButton(tr("Remove Selected"), tab);

    QFont nameFont = m_nameLabel->font();
    nameFont.setBold(true);
    m_nameLabel->setFont(nameFont);
    m_nameLabel->setWordWrap(true);
    m_infoLabel->setWordWrap(true);
    m_infoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_infoLabel->setStyleSheet(QStringLiteral("color:#a0a0a0;"));

    m_ratingCombo->addItem(tr("No rating"), 0);
    for (int stars = 1; stars <= 5; ++stars) {
        m_ratingCombo->addItem(QString(stars, QChar(0x2605)), stars);
    }
    m_labelCombo->addItem(tr("None"), QString());
    addLabelChoices(m_labelCombo);
    // Shown when the selected images differ.
    m_ratingCombo->setPlaceholderText(tr("Mixed"));
    m_labelCombo->setPlaceholderText(tr("Mixed"));

    m_keywordList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_keywordEdit->setPlaceholderText(tr("New keyword"));
    m_keywordEdit->setToolTip(tr("Type a keyword and press Return. Several keywords can be "
                                 "entered at once, separated by commas. With several images "
                                 "selected, the keyword is added to all of them."));
    QCompleter *completer = new QCompleter(m_knownKeywords, this);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains);
    m_keywordEdit->setCompleter(completer);

    QFormLayout *form = new QFormLayout;
    form->addRow(tr("Rating:"), m_ratingCombo);
    form->addRow(tr("Color label:"), m_labelCombo);
    QHBoxLayout *addRow = new QHBoxLayout;
    addRow->addWidget(m_keywordEdit, 1);
    addRow->addWidget(m_addButton);
    QVBoxLayout *layout = new QVBoxLayout(tab);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_nameLabel);
    layout->addWidget(m_infoLabel);
    layout->addLayout(form);
    layout->addWidget(new QLabel(tr("Keywords:"), tab));
    layout->addWidget(m_keywordList, 1);
    layout->addLayout(addRow);
    layout->addWidget(m_removeButton, 0, Qt::AlignLeft);

    connect(m_ratingCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (!m_keys.isEmpty() && index >= 0) {
                    emit ratingChanged(m_keys, m_ratingCombo->itemData(index).toInt());
                }
            });
    connect(m_labelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (!m_keys.isEmpty() && index >= 0) {
                    emit labelChanged(m_keys, m_labelCombo->itemData(index).toString());
                }
            });
    connect(m_addButton, &QPushButton::clicked, this, &CatalogPanel::addKeywords);
    connect(m_keywordEdit, &QLineEdit::returnPressed, this, &CatalogPanel::addKeywords);
    connect(m_removeButton, &QPushButton::clicked, this, &CatalogPanel::removeSelectedKeywords);
    return tab;
}

QWidget *CatalogPanel::createSearchPart()
{
    QWidget *tab = new QWidget(this);
    m_searchText = new QLineEdit(tab);
    m_searchRating = new QComboBox(tab);
    m_searchLabel = new QComboBox(tab);
    m_searchIso = new QComboBox(tab);
    m_searchKeyword = new QComboBox(tab);
    QPushButton *resetButton = new QPushButton(tr("Reset"), tab);

    m_searchText->setPlaceholderText(tr("File name, folder, camera, date..."));
    m_searchText->setClearButtonEnabled(true);
    m_searchRating->addItem(tr("Any"), 0);
    for (int stars = 1; stars <= 5; ++stars) {
        m_searchRating->addItem(
            stars < 5 ? tr("%1 or more").arg(QString(stars, QChar(0x2605)))
                      : QString(stars, QChar(0x2605)),
            stars);
    }
    m_searchLabel->addItem(tr("Any"), QString());
    addLabelChoices(m_searchLabel);
    m_searchIso->addItem(tr("Any"), 0);
    m_searchKeyword->addItem(tr("Any"), QString());

    QLabel *hint = new QLabel(
        tr("Finds images in all folders the catalog knows; Reset returns to the folder."),
        tab);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color:#a0a0a0;"));

    QFormLayout *form = new QFormLayout;
    // The fields use the width of the column, also on macOS.
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->addRow(tr("Text:"), m_searchText);
    form->addRow(tr("Rating:"), m_searchRating);
    form->addRow(tr("Color label:"), m_searchLabel);
    form->addRow(tr("ISO:"), m_searchIso);
    form->addRow(tr("Keyword:"), m_searchKeyword);
    QVBoxLayout *layout = new QVBoxLayout(tab);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(form);
    layout->addWidget(resetButton, 0, Qt::AlignLeft);
    layout->addWidget(hint);

    for (QComboBox *combo : {m_searchRating, m_searchLabel, m_searchIso, m_searchKeyword}) {
        connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this](int) { emitSearch(); });
    }
    connect(m_searchText, &QLineEdit::returnPressed, this, &CatalogPanel::emitSearch);
    connect(resetButton, &QPushButton::clicked, this, [this]() {
        resetSearch();
        emit searchRequested(QString());
    });
    return tab;
}

void CatalogPanel::setRecords(const QList<ImageCatalog::Record> &records, int missingCount)
{
    const QSignalBlocker ratingBlocker(m_ratingCombo);
    const QSignalBlocker labelBlocker(m_labelCombo);
    m_keys.clear();
    for (const ImageCatalog::Record &record : records) {
        m_keys.append(record.key);
    }
    const bool editable = !records.isEmpty();
    for (QWidget *widget : std::initializer_list<QWidget *>{
             m_ratingCombo, m_labelCombo, m_keywordList, m_keywordEdit, m_addButton,
             m_removeButton}) {
        widget->setEnabled(editable);
    }
    m_keywordList->clear();
    m_keywordEdit->clear();
    if (records.isEmpty()) {
        m_nameLabel->setText(tr("No image selected"));
        m_infoLabel->setText(tr("Select one or more images to edit what the catalog holds "
                                "about them."));
        m_ratingCombo->setCurrentIndex(0);
        m_labelCombo->setCurrentIndex(0);
        return;
    }

    const ImageCatalog::Record &first = records.first();
    QStringList lines;
    if (records.size() == 1) {
        m_nameLabel->setText(first.fileName);
        if (missingCount > 0) {
            lines.append(tr("The file is no longer in its folder."));
        }
        lines.append(QDir::toNativeSeparators(first.folder));
        for (const QString &line : {first.dateTaken, first.camera, first.lens,
                                    exposureText(first)}) {
            if (!line.isEmpty()) {
                lines.append(line);
            }
        }
    } else {
        m_nameLabel->setText(tr("%1 images selected").arg(records.size()));
        lines.append(tr("Rating, color label and keywords apply to all of them."));
        if (missingCount > 0) {
            lines.append(tr("%1 of them are no longer in their folder.").arg(missingCount));
        }
    }
    m_infoLabel->setText(lines.join(QLatin1Char('\n')));

    // A value all images share is shown; otherwise the field reads "Mixed".
    bool sameRating = true;
    bool sameLabel = true;
    QHash<QString, int> keywordUse;
    QStringList keywordOrder;
    for (const ImageCatalog::Record &record : records) {
        sameRating = sameRating && record.rating == first.rating;
        sameLabel = sameLabel && record.label == first.label;
        for (const QString &keyword : record.keywords) {
            if (++keywordUse[keyword] == 1) {
                keywordOrder.append(keyword);
            }
        }
    }
    m_ratingCombo->setCurrentIndex(sameRating ? m_ratingCombo->findData(first.rating) : -1);
    m_labelCombo->setCurrentIndex(sameLabel ? m_labelCombo->findData(first.label) : -1);
    keywordOrder.sort(Qt::CaseInsensitive);
    for (const QString &keyword : std::as_const(keywordOrder)) {
        const int used = keywordUse.value(keyword);
        const bool onAll = used == records.size();
        QListWidgetItem *item = new QListWidgetItem(
            onAll ? keyword : tr("%1  (%2 of %3)").arg(keyword).arg(used).arg(records.size()),
            m_keywordList);
        item->setData(kKeywordRole, keyword);
        if (!onAll) {
            item->setForeground(palette().color(QPalette::Disabled, QPalette::Text));
        }
    }
}

void CatalogPanel::setCatalogChoices(const QStringList &keywords, const QList<int> &isoValues)
{
    m_knownKeywords->setStringList(keywords);

    // The selectors keep what is chosen while their choices are renewed.
    m_updatingSearch = true;
    const int iso = m_searchIso->currentData().toInt();
    m_searchIso->clear();
    m_searchIso->addItem(tr("Any"), 0);
    for (int value : isoValues) {
        m_searchIso->addItem(QString::number(value), value);
    }
    m_searchIso->setCurrentIndex(std::max(0, m_searchIso->findData(iso)));

    const QString keyword = m_searchKeyword->currentData().toString();
    m_searchKeyword->clear();
    m_searchKeyword->addItem(tr("Any"), QString());
    for (const QString &known : keywords) {
        m_searchKeyword->addItem(known, known);
    }
    m_searchKeyword->setCurrentIndex(std::max(0, m_searchKeyword->findData(keyword)));
    m_updatingSearch = false;
}

void CatalogPanel::resetSearch()
{
    m_updatingSearch = true;
    m_searchText->clear();
    for (QComboBox *combo : {m_searchRating, m_searchLabel, m_searchIso, m_searchKeyword}) {
        combo->setCurrentIndex(0);
    }
    m_updatingSearch = false;
}

void CatalogPanel::emitSearch()
{
    if (m_updatingSearch) {
        return;
    }
    QStringList words;
    if (!m_searchText->text().trimmed().isEmpty()) {
        words.append(m_searchText->text().trimmed());
    }
    if (m_searchRating->currentData().toInt() > 0) {
        words.append(QStringLiteral("rating:%1").arg(m_searchRating->currentData().toInt()));
    }
    if (!m_searchLabel->currentData().toString().isEmpty()) {
        words.append(QStringLiteral("label:%1").arg(m_searchLabel->currentData().toString()));
    }
    if (m_searchIso->currentData().toInt() > 0) {
        words.append(QStringLiteral("iso:%1").arg(m_searchIso->currentData().toInt()));
    }
    // A keyword of several words is looked for as a whole.
    const QString keyword = m_searchKeyword->currentData().toString();
    if (!keyword.isEmpty()) {
        words.append(QStringLiteral("keyword:\"%1\"").arg(keyword));
    }
    emit searchRequested(words.join(QLatin1Char(' ')));
}

void CatalogPanel::addKeywords()
{
    if (m_keys.isEmpty()) {
        return;
    }
    QStringList added;
    const QStringList entered = m_keywordEdit->text().split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &part : entered) {
        const QString keyword = part.trimmed();
        if (!keyword.isEmpty() && !added.contains(keyword, Qt::CaseInsensitive)) {
            added.append(keyword);
        }
    }
    m_keywordEdit->clear();
    if (!added.isEmpty()) {
        emit keywordsAdded(m_keys, added);
    }
}

void CatalogPanel::removeSelectedKeywords()
{
    QStringList removed;
    const QList<QListWidgetItem *> selected = m_keywordList->selectedItems();
    for (const QListWidgetItem *item : selected) {
        removed.append(item->data(kKeywordRole).toString());
    }
    if (!m_keys.isEmpty() && !removed.isEmpty()) {
        emit keywordsRemoved(m_keys, removed);
    }
}
