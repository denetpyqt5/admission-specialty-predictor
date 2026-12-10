#ifndef SQLITERECOMMENDATIONSERVICE_H
#define SQLITERECOMMENDATIONSERVICE_H

#include "irecommendationservice.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QThread>

// Реализация IRecommendationService, выполняющая асинхронный поиск
// подходящих специальностей в локальной SQLite-базе kudapostupat.db.
class SqliteRecommendationService : public IRecommendationService
{
    Q_OBJECT
    QML_ELEMENT

public:
    explicit SqliteRecommendationService(QObject *parent = nullptr);
    ~SqliteRecommendationService() override;

    void submitRequest(const QJsonObject &request) override;
    bool isBusy() const override { return m_busy; }

private:
    QString resolveDatabasePath() const;
    static QJsonArray queryDatabase(const QString &dbPath,
                                    const QJsonObject &request,
                                    const QString &connectionName,
                                    QString &outError);

    QThread *m_worker = nullptr;
    bool m_busy = false;
    quint64 m_requestCounter = 0;
};

#endif // SQLITERECOMMENDATIONSERVICE_H
