// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QHash>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QString>

class QTimer;

namespace chatterino {

/// Loads and caches small profile pictures of Twitch channels
class AvatarLoader : public QObject
{
    Q_OBJECT

public:
    static AvatarLoader &instance();

    /// Returns the picture if it's loaded. Otherwise, this returns an empty
    /// pixmap, and `loaded` is emitted once it's available.
    QPixmap get(const QString &login);

    /// Loads a picture that isn't from Twitch. Use the same key for `get`.
    void load(const QString &key, const QString &url);

    Q_SIGNAL void loaded(const QString &login, const QPixmap &avatar);

private:
    explicit AvatarLoader(QObject *parent);

    void requestUsers();
    void download(const QString &login, const QString &url);

    QHash<QString, QPixmap> avatars_;
    /// Logins that were requested or will be requested
    QSet<QString> requested_;
    /// Logins that still have to be requested
    QStringList queue_;
    QTimer *timer_;
};

}  // namespace chatterino
