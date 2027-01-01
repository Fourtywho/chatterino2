// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Channel.hpp"

#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

namespace chatterino {

namespace youtube {
struct ChatMessage;
}  // namespace youtube

/// Read-only chat of a live stream on YouTube
class YouTubeChat final : public Channel
{
public:
    /// @param id see YouTube.hpp
    /// @param isWatching Messages are only requested while this returns true,
    ///                   because the number of requests per day is limited
    YouTubeChat(const QString &id, std::function<bool()> isWatching);

    const QString &getDisplayName() const override;
    const QString &getLocalizedName() const override;
    bool isWritable() const override;

private:
    void findChat();
    void poll();
    void addChatMessage(const youtube::ChatMessage &message);

    QString id_;
    QString displayName_;
    std::function<bool()> isWatching_;
    QString liveChatID_;
    QString nextPage_;
    bool connected_ = false;
    int errors_ = 0;
    /// Cancels requests once this is destroyed
    QObject context_;
    QTimer timer_;
};

}  // namespace chatterino
