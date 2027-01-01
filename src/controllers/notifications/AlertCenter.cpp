// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "controllers/notifications/AlertCenter.hpp"

#include "providers/twitch/api/Helix.hpp"
#include "singletons/Settings.hpp"

#include <QApplication>
#include <QPointer>
#include <QSystemTrayIcon>

namespace {

constexpr size_t MAX_ALERTS = 30;

/// Streams that started before that aren't news, e.g. after following a channel
constexpr qint64 MAX_STREAM_AGE_SECONDS = 15 * 60;

}  // namespace

namespace chatterino {

AlertCenter &AlertCenter::instance()
{
    static QPointer<AlertCenter> instance;
    if (instance == nullptr)
    {
        instance = new AlertCenter(QCoreApplication::instance());
    }
    return *instance;
}

AlertCenter::AlertCenter(QObject *parent)
    : QObject(parent)
{
    // The icon must be removed while the application still exists
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        delete this->trayIcon_;
        this->trayIcon_ = nullptr;
    });
}

void AlertCenter::updateLive(const std::vector<HelixStream> &streams)
{
    const auto now = QDateTime::currentDateTimeUtc();
    for (const auto &stream : streams)
    {
        if (stream.id.isEmpty() || this->knownStreams_.contains(stream.id))
        {
            continue;
        }
        this->knownStreams_.insert(stream.id);

        const auto startedAt =
            QDateTime::fromString(stream.startedAt, Qt::ISODate);
        if (!getSettings()->alertLive || !startedAt.isValid() ||
            startedAt.secsTo(now) > MAX_STREAM_AGE_SECONDS)
        {
            continue;
        }
        this->add({
            .kind = Kind::Live,
            .login = stream.userLogin,
            .title = stream.userName + " is live",
            .text = stream.gameName.isEmpty()
                        ? stream.title
                        : stream.gameName + ": " + stream.title,
            .time = startedAt.toLocalTime(),
        });
    }
}

void AlertCenter::addWhisper(const QString &login, const QString &displayName,
                             const QString &text)
{
    if (!getSettings()->alertWhispers)
    {
        return;
    }
    this->add({
        .kind = Kind::Whisper,
        .login = login,
        .title = "Whisper from " + displayName,
        .text = text,
        .time = QDateTime::currentDateTime(),
    });
}

const std::vector<AlertCenter::Alert> &AlertCenter::alerts() const
{
    return this->alerts_;
}

int AlertCenter::unread() const
{
    return this->unread_;
}

void AlertCenter::markAsRead()
{
    this->unread_ = 0;
    this->changed();
}

void AlertCenter::clear()
{
    this->alerts_.clear();
    this->markAsRead();
}

void AlertCenter::add(Alert alert)
{
    this->alerts_.push_back(alert);
    if (this->alerts_.size() > MAX_ALERTS)
    {
        this->alerts_.erase(this->alerts_.begin());
    }
    ++this->unread_;
    this->changed();

    if (!getSettings()->alertPopups || !QSystemTrayIcon::supportsMessages())
    {
        return;
    }
    if (this->trayIcon_ == nullptr)
    {
        // Notifications need an icon in the tray
        this->trayIcon_ = new QSystemTrayIcon(QApplication::windowIcon(), this);
        this->trayIcon_->setToolTip("Chatterino Watch");
        this->trayIcon_->show();
        const auto activateLast = [this] {
            if (!this->alerts_.empty())
            {
                // Copied, because handlers might change the list
                const auto last = this->alerts_.back();
                this->activated(last);
            }
        };
        QObject::connect(this->trayIcon_, &QSystemTrayIcon::messageClicked,
                         this, activateLast);
    }
    this->trayIcon_->showMessage(alert.title, alert.text,
                                 QApplication::windowIcon());
}

}  // namespace chatterino
