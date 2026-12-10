#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>

#include "constants.h"
#include "sqliterecommendationservice.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);

    // Основной сервис рекомендаций, читающий SQLite-базу kudapostupat.db
    SqliteRecommendationService recommendationService;
    recommendationService.setEndpoint(AppConstants::configuredApiEndpoint());

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(
        QStringLiteral("recommendationService"),
        &recommendationService);

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);
    engine.loadFromModule("asp", "Main");

    return QGuiApplication::exec();
}
