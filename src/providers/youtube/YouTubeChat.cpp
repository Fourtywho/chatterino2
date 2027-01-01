// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "providers/youtube/YouTubeChat.hpp"

#include "common/LinkParser.hpp"
#include "messages/Message.hpp"
#include "messages/MessageBuilder.hpp"
#include "messages/MessageColor.hpp"
#include "messages/MessageElement.hpp"
#include "providers/youtube/YouTube.hpp"
#include "util/Helpers.hpp"

#include <algorithm>

namespace {

/// Every request costs 5 of 10,000 units per day, so this is enough for about
/// five and a half hours
constexpr int MIN_POLLING_INTERVAL = 10'000;

constexpr int MAX_ERRORS = 5;

}  // namespace

namespace chatterino {

YouTubeChat::YouTubeChat(const QString &id, std::function<bool()> isWatching)
    : Channel(id, Type::Misc)
    , id_(id)
    , displayName_("YouTube chat")
    , isWatching_(std::move(isWatching))
{
    this->timer_.setSingleShot(true);
    QObject::connect(&this->timer_, &QTimer::timeout, &this->context_, [this] {
        this->poll();
    });

    const auto video = youtube::videoID(id);
    if (video.isEmpty())
    {
        this->addSystemMessage(
            youtube::hasApiKey()
                ? "This channel's chat couldn't be found."
                : "Add a YouTube API key in Settings > External tools to see "
                  "chat here.");
        return;
    }
    if (!youtube::hasApiKey())
    {
        this->addSystemMessage(
            "Add a YouTube API key in Settings > External tools to see chat "
            "here. Until then, you can open it in your browser: "
            "https://www.youtube.com/live_chat?is_popout=1&v=" +
            video);
        return;
    }
    this->findChat();
}

const QString &YouTubeChat::getDisplayName() const
{
    return this->displayName_;
}

const QString &YouTubeChat::getLocalizedName() const
{
    return this->displayName_;
}

bool YouTubeChat::isWritable() const
{
    return false;
}

void YouTubeChat::findChat()
{
    youtube::fetchVideos(
        {youtube::videoID(this->id_)}, &this->context_,
        [this](const auto &videos) {
            if (videos.empty() || videos.front().liveChatID.isEmpty())
            {
                this->addSystemMessage("This video doesn't have a live chat.");
                return;
            }
            this->displayName_ = videos.front().channelName;
            this->displayNameChanged.invoke();
            this->liveChatID_ = videos.front().liveChatID;
            this->poll();
        },
        [this](const QString &error) {
            this->addSystemMessage("Failed to load chat: " + error);
        });
}

void YouTubeChat::poll()
{
    if (!this->isWatching_())
    {
        // Check again later in case the stream is resumed
        this->timer_.start(MIN_POLLING_INTERVAL);
        return;
    }

    youtube::fetchChat(
        this->liveChatID_, this->nextPage_, &this->context_,
        [this](const auto &page) {
            this->errors_ = 0;
            if (!this->connected_)
            {
                this->connected_ = true;
                this->addSystemMessage("Connected to YouTube chat (read-only)");
            }
            for (const auto &message : page.messages)
            {
                this->addChatMessage(message);
            }
            if (page.ended)
            {
                this->addSystemMessage("The live chat ended.");
                return;
            }
            this->nextPage_ = page.nextPage;
            this->timer_.start(
                std::max(page.pollingInterval, MIN_POLLING_INTERVAL));
        },
        [this](const QString &error) {
            ++this->errors_;
            if (this->errors_ == 1)
            {
                this->addSystemMessage("Failed to load chat: " + error);
            }
            if (this->errors_ < MAX_ERRORS)
            {
                this->timer_.start(MIN_POLLING_INTERVAL * 3 * this->errors_);
            }
            else
            {
                this->addSystemMessage(
                    "Stopped loading chat. Reload the stream to try again.");
            }
        });
}

void YouTubeChat::addChatMessage(const youtube::ChatMessage &message)
{
    // The same colors as on YouTube for these, otherwise a different one for
    // each person like on Twitch
    MessageColor nameColor(getRandomColor(message.authorID));
    QString role;
    if (message.isOwner)
    {
        nameColor = MessageColor(QColor("#ffd600"));
        role = "[streamer]";
    }
    else if (message.isModerator)
    {
        nameColor = MessageColor(QColor("#5e84f1"));
        role = "[mod]";
    }
    else if (message.isMember)
    {
        nameColor = MessageColor(QColor("#2ba640"));
    }

    MessageBuilder builder;
    builder.emplace<TimestampElement>(message.time.toLocalTime().time());
    if (!role.isEmpty())
    {
        builder.emplace<TextElement>(role, MessageElementFlag::Username,
                                     nameColor, FontStyle::ChatMediumSmall);
    }
    // The text of events starts with the name already
    if (!message.isEvent)
    {
        builder.emplace<TextElement>(message.authorName + ':',
                                     MessageElementFlag::Username, nameColor,
                                     FontStyle::ChatMediumBold);
    }
    const auto textColor =
        message.isEvent ? nameColor : MessageColor(MessageColor::Text);
    for (const auto &word : message.text.split(' ', Qt::SkipEmptyParts))
    {
        if (const auto link = linkparser::parse(word))
        {
            builder.addLink(*link, word);
            continue;
        }
        builder.emplace<TextElement>(word, MessageElementFlag::Text, textColor);
    }

    builder->id = message.id;
    builder->loginName = message.authorName;
    builder->displayName = message.authorName;
    builder->messageText = message.text;
    builder->searchText = message.authorName + ": " + message.text;
    builder->flags.set(MessageFlag::DoNotLog);
    builder->flags.set(MessageFlag::DoNotTriggerNotification);
    this->addMessage(builder.release(), MessageContext::Original);
}

}  // namespace chatterino
