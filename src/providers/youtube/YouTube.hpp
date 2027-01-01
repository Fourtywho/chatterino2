// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>

#include <functional>
#include <vector>

class QObject;

/// YouTube channels and videos are identified by strings starting with
/// "youtube:", so that they can be used instead of a Twitch login:
///
/// - youtube:video/<id>
/// - youtube:channel/<id>
/// - youtube:@<handle>
/// - youtube:c/<name> and youtube:user/<name>
namespace chatterino::youtube {

bool isYouTube(const QString &id);

/// Parses links to videos and channels as well as handles like "@name".
/// Returns an empty string if this is something else.
QString parse(const QString &text);

/// ID of the video or an empty string if this isn't a video
QString videoID(const QString &id);
QString fromVideoID(const QString &videoID);

/// Link to the video or to the current live stream of the channel
QString url(const QString &id);

/// Title to show if nothing else is known
QString fallbackName(const QString &id);

/// Channels and videos the user wants to keep in the list
struct Saved {
    QString id;
    QString name;
};
std::vector<Saved> saved();
void save(const QString &id, const QString &name);
void remove(const QString &id);
/// Adds entries of another list. Returns the number of new ones.
int merge(const QString &json);

// Everything below uses the YouTube Data API. Callbacks aren't called after the
// caller was destroyed.

/// Did the user set an API key?
bool hasApiKey();

struct Video {
    QString id;
    QString title;
    QString channelID;
    QString channelName;
    QString liveChatID;
    QString startedAt;
    int viewers = 0;
    bool isLive = false;
};

using ErrorCallback = std::function<void(const QString &error)>;
using VideosCallback = std::function<void(const std::vector<Video> &videos)>;

/// Cost: 1 per 50 videos
void fetchVideos(const QStringList &videoIDs, const QObject *caller,
                 VideosCallback onSuccess, ErrorCallback onError);

/// Searches live videos. This is limited to 100 searches per day.
void searchLive(const QString &query, const QObject *caller,
                VideosCallback onSuccess, ErrorCallback onError);

/// Finds the live videos of a channel (see above for the format). Cost: 2, and
/// 1 more the first time a channel is used.
void fetchLiveOfChannel(const QString &id, const QObject *caller,
                        VideosCallback onSuccess, ErrorCallback onError);

/// Requests pictures of these channels. Cost: 1 per 50 channels
void fetchAvatars(
    const QStringList &channelIDs, const QObject *caller,
    std::function<void(const QString &channelID, const QString &url)> onAvatar);

struct ChatMessage {
    QString id;
    QString authorID;
    QString authorName;
    QString text;
    QDateTime time;
    bool isOwner = false;
    bool isModerator = false;
    bool isMember = false;
    /// Anything that isn't a regular message, e.g. a Super Chat
    bool isEvent = false;
};

struct ChatPage {
    std::vector<ChatMessage> messages;
    QString nextPage;
    int pollingInterval = 0;
    bool ended = false;
};

/// Cost: 5
void fetchChat(const QString &liveChatID, const QString &page,
               const QObject *caller,
               std::function<void(const ChatPage &)> onSuccess,
               ErrorCallback onError);

/// Requests the title and name of the channel. This doesn't need an API key.
void fetchTitle(
    const QString &id, const QObject *caller,
    std::function<void(const QString &title, const QString &channelName)>
        onSuccess);

}  // namespace chatterino::youtube
