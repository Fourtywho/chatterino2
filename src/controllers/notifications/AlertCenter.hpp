// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QDateTime>
#include <QObject>
#include <QSet>
#include <QString>

#include <vector>

class QSystemTrayIcon;

namespace chatterino {

struct HelixStream;

/// Recent events the user might want to know about, which are also shown as
/// desktop notifications
class AlertCenter : public QObject
{
    Q_OBJECT

public:
    enum class Kind {
        Live,
        Whisper,
    };

    struct Alert {
        Kind kind;
        /// Login of the channel or the sender
        QString login;
        QString title;
        QString text;
        QDateTime time;
    };

    static AlertCenter &instance();

    /// Must be called with all live channels of this list whenever they were
    /// loaded. Adds alerts for streams that just started.
    void updateLive(const std::vector<HelixStream> &streams);
    void addWhisper(const QString &login, const QString &displayName,
                    const QString &text);

    /// The latest alert is the last one
    const std::vector<Alert> &alerts() const;
    int unread() const;
    void markAsRead();
    void clear();

    Q_SIGNAL void changed();
    /// The user clicked a notification
    Q_SIGNAL void activated(const Alert &alert);

private:
    explicit AlertCenter(QObject *parent);

    void add(Alert alert);

    std::vector<Alert> alerts_;
    int unread_ = 0;
    /// IDs of streams that don't need an alert anymore
    QSet<QString> knownStreams_;
    /// Only exists once there was a notification
    QSystemTrayIcon *trayIcon_ = nullptr;
};

}  // namespace chatterino
