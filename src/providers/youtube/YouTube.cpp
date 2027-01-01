// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "providers/youtube/YouTube.hpp"

#include "common/network/NetworkRequest.hpp"
#include "common/network/NetworkResult.hpp"
#include "singletons/Settings.hpp"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QTextDocumentFragment>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <memory>

namespace {

using namespace chatterino;
using namespace chatterino::youtube;

const QString PREFIX = QStringLiteral("youtube:");
const QString VIDEO_PREFIX = QStringLiteral("youtube:video/");
const QString CHANNEL_PREFIX = QStringLiteral("youtube:channel/");

// Limit by YouTube
constexpr qsizetype MAX_IDS = 50;

QString apiKey()
{
    return getSettings()->youtubeApiKey.getValue().trimmed();
}

QString describeError(const NetworkResult &result)
{
    const auto error = result.parseJson()["error"].toObject();
    const auto reason =
        error["errors"].toArray().at(0).toObject()["reason"].toString();
    if (reason == "quotaExceeded" || reason == "rateLimitExceeded" ||
        reason == "dailyLimitExceeded")
    {
        return "today's limit of your YouTube API key is used up. It resets at "
               "midnight Pacific time.";
    }
    // This is HTML sometimes
    const auto message =
        QTextDocumentFragment::fromHtml(error["message"].toString())
            .toPlainText();
    return message.isEmpty() ? result.formatError() : message;
}

void request(const QString &path,
             const QList<std::pair<QString, QString>> &query,
             const QObject *caller,
             std::function<void(const QJsonObject &)> onSuccess,
             ErrorCallback onError)
{
    QUrl url("https://www.googleapis.com/youtube/v3/" + path);
    QUrlQuery urlQuery;
    for (const auto &[key, value] : query)
    {
        urlQuery.addQueryItem(
            key, QString::fromLatin1(QUrl::toPercentEncoding(value)));
    }
    url.setQuery(urlQuery);

    NetworkRequest(url)
        .caller(caller)
        .timeout(20000)
        // Unlike the query, headers don't end up in logs
        .header("X-Goog-Api-Key", apiKey())
        .onSuccess([onSuccess](const NetworkResult &result) {
            onSuccess(result.parseJson());
        })
        .onError([onError](const NetworkResult &result) {
            onError(describeError(result));
        })
        .execute();
}

Video parseVideo(const QJsonObject &json)
{
    const auto snippet = json["snippet"].toObject();
    const auto live = json["liveStreamingDetails"].toObject();
    return {
        .id = json["id"].toString(),
        .title = snippet["title"].toString(),
        .channelID = snippet["channelId"].toString(),
        .channelName = snippet["channelTitle"].toString(),
        .liveChatID = live["activeLiveChatId"].toString(),
        .startedAt = live["actualStartTime"].toString(),
        // This is a string and might be hidden
        .viewers = live["concurrentViewers"].toString().toInt(),
        .isLive = snippet["liveBroadcastContent"].toString() == "live",
    };
}

/// Channel IDs of handles
QHash<QString, QString> &resolvedChannels()
{
    static QHash<QString, QString> channels;
    return channels;
}

/// Finds live videos in the most recent uploads. This is a lot cheaper than
/// searching.
void fetchLiveUploads(const QString &channelID, const QObject *caller,
                      VideosCallback onSuccess, ErrorCallback onError)
{
    request(
        "playlistItems",
        {
            {"part", "contentDetails"},
            {"maxResults", "10"},
            // The list of uploads has the same ID with a different prefix
            {"playlistId", "UU" + channelID.mid(2)},
        },
        caller,
        [caller = QPointer(caller), onSuccess,
         onError](const QJsonObject &root) {
            QStringList ids;
            for (const auto &item : root["items"].toArray())
            {
                ids.append(item.toObject()["contentDetails"]
                               .toObject()["videoId"]
                               .toString());
            }
            if (caller.isNull())
            {
                return;
            }
            fetchVideos(
                ids, caller,
                [onSuccess](auto videos) {
                    std::erase_if(videos, [](const auto &video) {
                        return !video.isLive;
                    });
                    onSuccess(videos);
                },
                onError);
        },
        onError);
}

void setSaved(const std::vector<Saved> &entries)
{
    QJsonArray array;
    for (const auto &entry : entries)
    {
        array.append(QJsonObject{{"id", entry.id}, {"name", entry.name}});
    }
    getSettings()->youtubeChannels =
        QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

std::vector<Saved> parseSaved(const QString &json)
{
    std::vector<Saved> result;
    for (const auto &item : QJsonDocument::fromJson(json.toUtf8()).array())
    {
        const auto object = item.toObject();
        const auto id = object["id"].toString();
        if (isYouTube(id))
        {
            result.push_back({id, object["name"].toString()});
        }
    }
    return result;
}

}  // namespace

namespace chatterino::youtube {

bool isYouTube(const QString &id)
{
    return id.startsWith(PREFIX);
}

QString parse(const QString &text)
{
    static const QRegularExpression handleRegex(
        R"(^@[\w.\-·]{2,60}$)", QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression videoRegex(R"(^[\w-]{11}$)");
    static const QRegularExpression channelRegex(R"(^UC[\w-]{22}$)");

    auto trimmed = text.trimmed();
    if (handleRegex.match(trimmed).hasMatch())
    {
        return PREFIX + trimmed;
    }

    if (!trimmed.contains("://"))
    {
        trimmed.prepend("https://");
    }
    const QUrl url(trimmed);
    auto host = url.host().toLower();
    if (host != "youtu.be" && host != "youtube.com" &&
        !host.endsWith(".youtube.com"))
    {
        return {};
    }

    const auto parts = url.path().split('/', Qt::SkipEmptyParts);
    const auto first = parts.value(0);
    const auto second = parts.value(1);

    QString video;
    if (host == "youtu.be")
    {
        video = first;
    }
    else if (first == "watch")
    {
        video = QUrlQuery(url).queryItemValue("v");
    }
    else if (first == "live" || first == "embed" || first == "shorts" ||
             first == "v")
    {
        video = second;
    }
    if (videoRegex.match(video).hasMatch())
    {
        return VIDEO_PREFIX + video;
    }

    if (handleRegex.match(first).hasMatch())
    {
        return PREFIX + first;
    }
    if (first == "channel" && channelRegex.match(second).hasMatch())
    {
        return CHANNEL_PREFIX + second;
    }
    if ((first == "c" || first == "user") && !second.isEmpty())
    {
        return PREFIX + first + '/' + second;
    }
    return {};
}

QString videoID(const QString &id)
{
    return id.startsWith(VIDEO_PREFIX) ? id.mid(VIDEO_PREFIX.size())
                                       : QString{};
}

QString fromVideoID(const QString &videoID)
{
    return VIDEO_PREFIX + videoID;
}

QString url(const QString &id)
{
    const auto video = videoID(id);
    if (!video.isEmpty())
    {
        return "https://www.youtube.com/watch?v=" + video;
    }
    return "https://www.youtube.com/" + id.mid(PREFIX.size()) + "/live";
}

QString fallbackName(const QString &id)
{
    return videoID(id).isEmpty() ? id.mid(PREFIX.size())
                                 : QString("YouTube video");
}

std::vector<Saved> saved()
{
    return parseSaved(getSettings()->youtubeChannels);
}

void save(const QString &id, const QString &name)
{
    auto entries = saved();
    const auto it = std::ranges::find(entries, id, &Saved::id);
    if (it == entries.end())
    {
        entries.push_back({id, name});
    }
    else if (!name.isEmpty())
    {
        it->name = name;
    }
    setSaved(entries);
}

void remove(const QString &id)
{
    auto entries = saved();
    if (std::erase_if(entries, [&](const auto &entry) {
            return entry.id == id;
        }) > 0)
    {
        setSaved(entries);
    }
}

int merge(const QString &json)
{
    auto entries = saved();
    int added = 0;
    for (const auto &entry : parseSaved(json))
    {
        if (!std::ranges::contains(entries, entry.id, &Saved::id))
        {
            entries.push_back(entry);
            ++added;
        }
    }
    if (added > 0)
    {
        setSaved(entries);
    }
    return added;
}

bool hasApiKey()
{
    return !apiKey().isEmpty();
}

void fetchVideos(const QStringList &videoIDs, const QObject *caller,
                 VideosCallback onSuccess, ErrorCallback onError)
{
    if (videoIDs.isEmpty())
    {
        onSuccess({});
        return;
    }

    struct State {
        std::vector<Video> videos;
        int pending = 0;
        bool failed = false;
    };
    auto state = std::make_shared<State>();
    state->pending = int((videoIDs.size() + MAX_IDS - 1) / MAX_IDS);
    for (qsizetype i = 0; i < videoIDs.size(); i += MAX_IDS)
    {
        request(
            "videos",
            {
                {"part", "snippet,liveStreamingDetails"},
                {"maxResults", QString::number(MAX_IDS)},
                {"id", videoIDs.mid(i, MAX_IDS).join(',')},
            },
            caller,
            [state, onSuccess](const QJsonObject &root) {
                for (const auto &item : root["items"].toArray())
                {
                    state->videos.push_back(parseVideo(item.toObject()));
                }
                --state->pending;
                if (state->pending == 0 && !state->failed)
                {
                    onSuccess(state->videos);
                }
            },
            [state, onError](const QString &error) {
                --state->pending;
                if (!state->failed)
                {
                    state->failed = true;
                    onError(error);
                }
            });
    }
}

void searchLive(const QString &query, const QObject *caller,
                VideosCallback onSuccess, ErrorCallback onError)
{
    request(
        "search",
        {
            {"part", "snippet"},
            {"type", "video"},
            {"eventType", "live"},
            {"maxResults", "25"},
            {"q", query},
        },
        caller,
        [caller = QPointer(caller), onSuccess,
         onError](const QJsonObject &root) {
            QStringList ids;
            for (const auto &item : root["items"].toArray())
            {
                ids.append(
                    item.toObject()["id"].toObject()["videoId"].toString());
            }
            if (!caller.isNull())
            {
                // The search doesn't return the number of viewers
                fetchVideos(ids, caller, onSuccess, onError);
            }
        },
        onError);
}

void fetchLiveOfChannel(const QString &id, const QObject *caller,
                        VideosCallback onSuccess, ErrorCallback onError)
{
    if (id.startsWith(CHANNEL_PREFIX))
    {
        fetchLiveUploads(id.mid(CHANNEL_PREFIX.size()), caller, onSuccess,
                         onError);
        return;
    }

    const auto known = resolvedChannels().value(id);
    if (!known.isEmpty())
    {
        fetchLiveUploads(known, caller, onSuccess, onError);
        return;
    }

    const auto name = id.mid(PREFIX.size());
    if (!name.startsWith('@') && !name.startsWith("user/"))
    {
        onError("only links with a handle or ID can be looked up");
        return;
    }
    request(
        "channels",
        {
            {"part", "id"},
            name.startsWith('@')
                ? std::pair<QString, QString>{"forHandle", name}
                : std::pair<QString, QString>{"forUsername",
                                              name.section('/', 1)},
        },
        caller,
        [id, caller = QPointer(caller), onSuccess,
         onError](const QJsonObject &root) {
            const auto channelID =
                root["items"].toArray().at(0).toObject()["id"].toString();
            if (channelID.isEmpty())
            {
                onError("this channel doesn't exist");
                return;
            }
            resolvedChannels().insert(id, channelID);
            if (!caller.isNull())
            {
                fetchLiveUploads(channelID, caller, onSuccess, onError);
            }
        },
        onError);
}

void fetchAvatars(
    const QStringList &channelIDs, const QObject *caller,
    std::function<void(const QString &channelID, const QString &url)> onAvatar)
{
    for (qsizetype i = 0; i < channelIDs.size(); i += MAX_IDS)
    {
        request(
            "channels",
            {
                {"part", "snippet"},
                {"maxResults", QString::number(MAX_IDS)},
                {"id", channelIDs.mid(i, MAX_IDS).join(',')},
            },
            caller,
            [onAvatar](const QJsonObject &root) {
                for (const auto &item : root["items"].toArray())
                {
                    const auto channel = item.toObject();
                    onAvatar(channel["id"].toString(),
                             channel["snippet"]["thumbnails"]["default"]["url"]
                                 .toString());
                }
            },
            [](const QString &) {
                // The list also works without pictures
            });
    }
}

void fetchChat(const QString &liveChatID, const QString &page,
               const QObject *caller,
               std::function<void(const ChatPage &)> onSuccess,
               ErrorCallback onError)
{
    QList<std::pair<QString, QString>> query{
        {"part", "id,snippet,authorDetails"},
        {"liveChatId", liveChatID},
        {"maxResults", "500"},
    };
    if (!page.isEmpty())
    {
        query.append({"pageToken", page});
    }

    request(
        "liveChat/messages", query, caller,
        [onSuccess](const QJsonObject &root) {
            ChatPage result{
                .nextPage = root["nextPageToken"].toString(),
                .pollingInterval = root["pollingIntervalMillis"].toInt(),
                .ended = root.contains("offlineAt"),
            };
            for (const auto &value : root["items"].toArray())
            {
                const auto item = value.toObject();
                const auto snippet = item["snippet"];
                const auto author = item["authorDetails"];
                const auto type = snippet["type"].toString();
                if (type == "chatEndedEvent")
                {
                    result.ended = true;
                    continue;
                }
                const auto text = snippet["displayMessage"].toString();
                if (text.isEmpty())
                {
                    continue;
                }
                result.messages.push_back({
                    .id = item["id"].toString(),
                    .authorID = author["channelId"].toString(),
                    .authorName = author["displayName"].toString(),
                    .text = text,
                    .time = QDateTime::fromString(
                        snippet["publishedAt"].toString(), Qt::ISODate),
                    .isOwner = author["isChatOwner"].toBool(),
                    .isModerator = author["isChatModerator"].toBool(),
                    .isMember = author["isChatSponsor"].toBool(),
                    .isEvent = type != "textMessageEvent",
                });
            }
            onSuccess(result);
        },
        onError);
}

void fetchTitle(
    const QString &id, const QObject *caller,
    std::function<void(const QString &title, const QString &channelName)>
        onSuccess)
{
    if (videoID(id).isEmpty())
    {
        // Only videos are supported
        return;
    }
    QUrl url("https://www.youtube.com/oembed");
    QUrlQuery query;
    query.addQueryItem("format", "json");
    query.addQueryItem(
        "url", QString::fromLatin1(QUrl::toPercentEncoding(youtube::url(id))));
    url.setQuery(query);
    NetworkRequest(url)
        .caller(caller)
        .onSuccess([onSuccess](const NetworkResult &result) {
            const auto root = result.parseJson();
            onSuccess(root["title"].toString(), root["author_name"].toString());
        })
        .execute();
}

}  // namespace chatterino::youtube
