#ifndef PROFILESTORAGE_H
#define PROFILESTORAGE_H

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QStandardPaths>
#include <QString>
#include <QtQml/qqmlregistration.h>

class ProfileStorage : public QObject
{
    Q_OBJECT
    QML_ELEMENT

public:
    explicit ProfileStorage(QObject *parent = nullptr)
        : QObject(parent)
    {
    }

    Q_INVOKABLE QString loadJson() const
    {
        QFile file(storageFilePath());
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return QString::fromUtf8(file.readAll());
    }

    Q_INVOKABLE bool saveJson(const QString &jsonText) const
    {
        const QString path = storageFilePath();
        QDir().mkpath(QFileInfo(path).absolutePath());

        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;

        file.write(jsonText.toUtf8());
        file.flush();
        return true;
    }

    Q_INVOKABLE QString storagePath() const
    {
        return storageFilePath();
    }

private:
    static QString storageFilePath()
    {
        const QString appDir = QCoreApplication::applicationDirPath();
        if (!appDir.isEmpty()) {
            const QFileInfo dirInfo(appDir);
            if (dirInfo.exists() && dirInfo.isWritable())
                return QDir(appDir).filePath(QStringLiteral("profile.json"));
        }

        QString fallback = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (fallback.isEmpty())
            fallback = QDir::currentPath();
        return QDir(fallback).filePath(QStringLiteral("profile.json"));
    }
};

#endif // PROFILESTORAGE_H
