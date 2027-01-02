// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "providers/twitch/eventsub/RaidNotifier.hpp"

#include "Application.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "providers/twitch/eventsub/Controller.hpp"
#include "providers/twitch/TwitchAccount.hpp"
#include "util/PostToThread.hpp"

#include <QCoreApplication>
#include <QPointer>

namespace chatterino::eventsub {

RaidNotifier &RaidNotifier::instance()
{
    static QPointer<RaidNotifier> instance;
    if (instance == nullptr)
    {
        instance = new RaidNotifier(QCoreApplication::instance());
    }
    return *instance;
}

QString RaidNotifier::status(const QString &broadcasterID) const
{
    return this->statuses_.value(broadcasterID, "connecting");
}

void RaidNotifier::setStatus(const QString &broadcasterID,
                             const QString &status)
{
    runInGuiThread([broadcasterID, status] {
        if (!isAppAboutToQuit())
        {
            RaidNotifier::instance().statuses_[broadcasterID] = status;
        }
    });
}

SubscriptionHandle subscribeToRaids(const QString &broadcasterID)
{
    const auto account = getApp()->getAccounts()->twitch.getCurrent();
    if (account->isAnon() || broadcasterID.isEmpty())
    {
        return nullptr;
    }

    return getApp()->getEventSub()->subscribe(SubscriptionRequest{
        .subscriptionType = "channel.raid",
        .subscriptionVersion = "1",
        .ownerTwitchUserID = account->getUserId(),
        .conditions = {{"from_broadcaster_user_id", broadcasterID}},
    });
}

}  // namespace chatterino::eventsub
