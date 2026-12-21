#ifndef CATALOGPANEL_H
#define CATALOGPANEL_H

#include "ImageCatalog.h"

#include <QList>
#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStringListModel;

// The right column beside the image grid, titled "Catalog", in two parts:
// - on top, the search: selectors (rating, color label, ISO, keyword) and a
//   text field that together make a search across the catalog;
// - below, the catalog records of the selected images. Rating, color label
//   and keywords can be set, for one image or for several at once.
class CatalogPanel : public QWidget
{
    Q_OBJECT

public:
    explicit CatalogPanel(QWidget *parent = nullptr);

    // Shows the records of the selected images; none clears the tab.
    // missingCount is how many of them are no longer in their folder.
    void setRecords(const QList<ImageCatalog::Record> &records, int missingCount);
    // What the catalog holds, for the suggestions and the selectors.
    void setCatalogChoices(const QStringList &keywords, const QList<int> &isoValues);
    // Empties the selectors of the search without starting one.
    void resetSearch();

signals:
    void ratingChanged(const QStringList &keys, int rating);
    void labelChanged(const QStringList &keys, const QString &label);
    void keywordsAdded(const QStringList &keys, const QStringList &keywords);
    void keywordsRemoved(const QStringList &keys, const QStringList &keywords);
    // The query the selectors stand for, empty when nothing is selected.
    void searchRequested(const QString &query);

private:
    QWidget *createImagePart();
    QWidget *createSearchPart();
    void addKeywords();
    void removeSelectedKeywords();
    void emitSearch();

    QStringList m_keys;
    // Selected images
    QLabel *m_nameLabel;
    QLabel *m_infoLabel;
    QComboBox *m_ratingCombo;
    QComboBox *m_labelCombo;
    QListWidget *m_keywordList;
    QLineEdit *m_keywordEdit;
    QPushButton *m_addButton;
    QPushButton *m_removeButton;
    QStringListModel *m_knownKeywords;
    // Search
    QLineEdit *m_searchText;
    QComboBox *m_searchRating;
    QComboBox *m_searchLabel;
    QComboBox *m_searchIso;
    QComboBox *m_searchKeyword;
    bool m_updatingSearch = false;
};

#endif // CATALOGPANEL_H
