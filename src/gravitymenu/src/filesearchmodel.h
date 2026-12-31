#pragma once

#include <QObject>
#include <QTimer>
#include <QVariantList>

class QFutureWatcherBase;

class FileSearchModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)
    Q_PROPERTY(QString query READ query NOTIFY queryChanged)

public:
    explicit FileSearchModel(QObject *parent = nullptr);

    QVariantList results() const { return m_results; }
    bool searching() const { return m_searching; }
    QString query() const { return m_query; }

    Q_INVOKABLE void search(const QString &query);
    Q_INVOKABLE void clear();

signals:
    void resultsChanged();
    void searchingChanged();
    void queryChanged();

private:
    struct Outcome {
        int generation = 0;
        QVariantList results;
    };

    void startSearch();
    void setSearching(bool searching);

    QVariantList m_results;
    QString m_query;
    bool m_searching = false;
    int m_generation = 0;
    QTimer m_debounce;
};
