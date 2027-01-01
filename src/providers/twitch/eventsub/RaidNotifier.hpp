// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "providers/twitch/eventsub/SubscriptionHandle.hpp"

#include <QObject>
#include <QString>

namespace chatterino::eventsub {

/// Emits raids of channels that were subscribed to with `subscribeToRaids`
class RaidNotifier : public QObject
{
    Q_OBJECT

public:
    /// Must be called from the GUI thread
    static RaidNotifier &instance();

    Q_SIGNAL void raided(const QString &fromUserID, const QString &toLogin,
                         const QString &toName);

private:
    using QObject::QObject;
};

/// Subscribe to raids started by this channel. Returns null if the user isn't
/// logged in.
SubscriptionHandle subscribeToRaids(const QString &broadcasterID);

}  // namespace chatterino::eventsub
