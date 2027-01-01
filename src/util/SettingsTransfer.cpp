// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "util/SettingsTransfer.hpp"

#include "Application.hpp"
#include "common/Version.hpp"
#include "providers/youtube/YouTube.hpp"
#include "singletons/Paths.hpp"
#include "singletons/Settings.hpp"
#include "singletons/WindowManager.hpp"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStringList>

namespace {

const QString FORMAT = QStringLiteral("chatterino-watch-settings");
const QString SETTINGS_FILE = QStringLiteral("settings.json");
const QString LAYOUT_FILE = QStringLiteral("window-layout.json");
const QString PENDING_FILE = QStringLiteral("import-pending.json");

bool restartRequested = false;

/// Logins, keys and paths that only make sense on this computer. These are
/// never exported, and importing settings doesn't change them.
const QList<QStringList> &localSettings()
{
    static const QList<QStringList> paths{
        {"accounts"},
        {"cache"},
        {"external", "imageUploader", "headers"},
        {"external", "mpv"},
        {"external", "streamlink", "customPath"},
        {"external", "streamlink", "useCustomPath"},
        {"external", "youtube", "apiKey"},
    };
    return paths;
}

const QStringList STREAMLINK_OPTIONS{"external", "streamlink", "options"};

QJsonValue getPath(const QJsonObject &object, const QStringList &path)
{
    QJsonValue value = object;
    for (const auto &key : path)
    {
        // Unlike operator[], this returns undefined for missing keys
        value = value.toObject().value(key);
    }
    return value;
}

/// Sets or removes (if the value is undefined) a nested value
void setPath(QJsonObject &object, const QStringList &path,
             const QJsonValue &value)
{
    const auto &key = path.front();
    if (path.size() == 1)
    {
        if (value.isUndefined())
        {
            object.remove(key);
        }
        else
        {
            object[key] = value;
        }
        return;
    }
    if (value.isUndefined() && !object.contains(key))
    {
        return;
    }
    auto child = object[key].toObject();
    setPath(child, path.mid(1), value);
    object[key] = child;
}

QJsonObject readObject(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

bool writeObject(const QString &path, const QJsonObject &object)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
    {
        return false;
    }
    file.write(QJsonDocument(object).toJson());
    return file.commit();
}

/// People add their token to these options to avoid ads
bool mayContainToken(const QString &options)
{
    return options.contains("oauth", Qt::CaseInsensitive) ||
           options.contains("authorization", Qt::CaseInsensitive) ||
           options.contains("cookie", Qt::CaseInsensitive) ||
           options.contains("password", Qt::CaseInsensitive) ||
           options.contains("token", Qt::CaseInsensitive);
}

}  // namespace

namespace chatterino::transfer {

QString exportTo(const QString &path)
{
    getApp()->getWindows()->save();
    getSettings()->requestSave();

    const QDir directory(getApp()->getPaths().settingsDirectory);
    auto settings = readObject(directory.filePath(SETTINGS_FILE));
    if (settings.isEmpty())
    {
        return "The current settings couldn't be read.";
    }
    for (const auto &local : localSettings())
    {
        setPath(settings, local, QJsonValue::Undefined);
    }
    if (mayContainToken(getPath(settings, STREAMLINK_OPTIONS).toString()))
    {
        setPath(settings, STREAMLINK_OPTIONS, QJsonValue::Undefined);
    }

    const QJsonObject root{
        {"format", FORMAT},
        {"version", QString(WATCH_VERSION)},
        {"exportedAt", QDateTime::currentDateTime().toString(Qt::ISODate)},
        {"watchlist", getSettings()->watchlist.getValue()},
        {"youtubeChannels", getSettings()->youtubeChannels.getValue()},
        {"settings", settings},
        {"windowLayout", readObject(directory.filePath(LAYOUT_FILE))},
    };
    return writeObject(path, root) ? QString{}
                                   : "The file couldn't be written: " + path;
}

Preview open(const QString &path)
{
    const auto root = readObject(path);
    if (root["format"].toString() != FORMAT || !root["settings"].isObject())
    {
        return {.error = "This file wasn't exported by Chatterino Watch."};
    }
    return {
        .version = root["version"].toString(),
        .watchlist = root["watchlist"].toString(),
        .youtubeChannels = root["youtubeChannels"].toString(),
    };
}

int importWatchlists(const Preview &preview)
{
    auto logins =
        getSettings()->watchlist.getValue().split(',', Qt::SkipEmptyParts);
    int added = 0;
    for (const auto &login : preview.watchlist.split(',', Qt::SkipEmptyParts))
    {
        if (!logins.contains(login, Qt::CaseInsensitive))
        {
            logins.append(login.toLower());
            ++added;
        }
    }
    if (added > 0)
    {
        getSettings()->watchlist = logins.join(',');
    }
    added += youtube::merge(preview.youtubeChannels);
    getSettings()->requestSave();
    return added;
}

QString importOnNextStart(const QString &path)
{
    const auto preview = open(path);
    if (!preview.error.isEmpty())
    {
        return preview.error;
    }
    const QDir directory(getApp()->getPaths().settingsDirectory);
    if (!writeObject(directory.filePath(PENDING_FILE), readObject(path)))
    {
        return "The settings couldn't be saved.";
    }
    return {};
}

void applyPendingImport(const QString &settingsDirectory)
{
    const QDir directory(settingsDirectory);
    const auto pendingPath = directory.filePath(PENDING_FILE);
    if (!QFile::exists(pendingPath))
    {
        return;
    }
    const auto pending = readObject(pendingPath);
    // Don't try this again if something goes wrong
    QFile::remove(pendingPath);
    auto settings = pending["settings"].toObject();
    if (pending["format"].toString() != FORMAT || settings.isEmpty())
    {
        return;
    }

    for (const auto &name : {SETTINGS_FILE, LAYOUT_FILE})
    {
        const auto backup = directory.filePath(name + ".before-import");
        QFile::remove(backup);
        QFile::copy(directory.filePath(name), backup);
    }

    const auto current = readObject(directory.filePath(SETTINGS_FILE));
    for (const auto &local : localSettings())
    {
        setPath(settings, local, getPath(current, local));
    }
    if (getPath(settings, STREAMLINK_OPTIONS).isUndefined())
    {
        // These weren't exported
        setPath(settings, STREAMLINK_OPTIONS,
                getPath(current, STREAMLINK_OPTIONS));
    }
    writeObject(directory.filePath(SETTINGS_FILE), settings);

    const auto layout = pending["windowLayout"].toObject();
    if (!layout.isEmpty())
    {
        writeObject(directory.filePath(LAYOUT_FILE), layout);
    }
}

void requestRestart()
{
    restartRequested = true;
    QApplication::quit();
}

bool isRestartRequested()
{
    return restartRequested;
}

}  // namespace chatterino::transfer
