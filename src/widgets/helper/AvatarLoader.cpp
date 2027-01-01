// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/helper/AvatarLoader.hpp"

#include "common/network/NetworkRequest.hpp"
#include "common/network/NetworkResult.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "providers/youtube/YouTube.hpp"

#include <QCoreApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QTimer>

#include <algorithm>

namespace {

// Limit by Twitch
constexpr qsizetype MAX_LOGINS_PER_REQUEST = 100;

QPixmap makeRound(const QPixmap &source)
{
    QPixmap result(source.size());
    result.fill(Qt::transparent);

    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath path;
    path.addEllipse(result.rect());
    painter.setClipPath(path);
    painter.drawPixmap(0, 0, source);
    return result;
}

}  // namespace

namespace chatterino {

AvatarLoader &AvatarLoader::instance()
{
    // Pixmaps must not outlive the application
    static QPointer<AvatarLoader> instance;
    if (instance == nullptr)
    {
        instance = new AvatarLoader(QCoreApplication::instance());
    }
    return *instance;
}

AvatarLoader::AvatarLoader(QObject *parent)
    : QObject(parent)
    , timer_(new QTimer(this))
{
    // Combine requests of many channels
    this->timer_->setSingleShot(true);
    this->timer_->setInterval(50);
    QObject::connect(this->timer_, &QTimer::timeout, this,
                     &AvatarLoader::requestUsers);
}

QPixmap AvatarLoader::get(const QString &login)
{
    const auto it = this->avatars_.constFind(login);
    if (it != this->avatars_.cend())
    {
        return *it;
    }

    if (!youtube::isYouTube(login) && !this->requested_.contains(login))
    {
        this->requested_.insert(login);
        this->queue_.append(login);
        if (!this->timer_->isActive())
        {
            this->timer_->start();
        }
    }
    return {};
}

void AvatarLoader::load(const QString &key, const QString &url)
{
    if (!this->requested_.contains(key))
    {
        this->requested_.insert(key);
        this->download(key, url);
    }
}

void AvatarLoader::requestUsers()
{
    const auto logins = this->queue_.mid(0, MAX_LOGINS_PER_REQUEST);
    this->queue_ = this->queue_.mid(logins.size());
    if (logins.isEmpty())
    {
        return;
    }

    QPointer self(this);
    getHelix()->fetchUsers(
        {}, logins,
        [self](const auto &users) {
            if (self == nullptr)
            {
                return;
            }
            for (const auto &user : users)
            {
                self->download(user.login, user.profileImageUrl);
            }
        },
        [self, logins] {
            if (self == nullptr)
            {
                return;
            }
            // Allow trying again the next time these are needed
            for (const auto &login : logins)
            {
                self->requested_.remove(login);
            }
        });

    if (!this->queue_.isEmpty())
    {
        this->timer_->start();
    }
}

void AvatarLoader::download(const QString &login, const QString &url)
{
    if (url.isEmpty())
    {
        return;
    }

    auto smallUrl = url;
    smallUrl.replace("300x300", "70x70");
    NetworkRequest(QUrl(smallUrl))
        .cache()
        .caller(this)
        .onSuccess([this, login](const NetworkResult &result) {
            QPixmap avatar;
            if (avatar.loadFromData(result.getData()))
            {
                avatar = makeRound(avatar);
                this->avatars_.insert(login, avatar);
                this->loaded(login, avatar);
            }
        })
        .execute();
}

}  // namespace chatterino
