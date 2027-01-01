// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "providers/twitch/api/Helix.hpp"
#include "util/CancellationToken.hpp"
#include "widgets/BaseWidget.hpp"

#include <QElapsedTimer>

#include <map>
#include <vector>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPoint;
class QStandardItemModel;
class QTableView;
class QTimer;

namespace chatterino {

class ChannelDelegate;
class ChannelListFilterModel;
class WatchView;
class Window;

/// Searchable list of channels and their live status
class ChannelList : public BaseWidget
{
    Q_OBJECT

public:
    enum class Source {
        /// Channels the current user follows
        Following,
        /// Channels from the watchlist setting
        Watchlist,
        /// Popular streams in the categories of followed live channels
        Discover,
        /// Results of searching all of Twitch
        Search,
        /// Saved channels and search results on YouTube
        YouTube,
    };

    /// @param window Tabs are opened in this window
    /// @param watchView Streams are opened here. May be null to use an external
    ///                  player instead.
    /// @param compact The list is part of the sidebar: Only show the channel and
    ///                viewer columns (the title and category are shown in a
    ///                tooltip) and always watch channels when clicking them.
    ChannelList(Source source, Window *window, WatchView *watchView,
                QWidget *parent, bool compact);

    void focusSearch();
    /// Filters this list. For Source::Search, this starts a new search.
    void setQuery(const QString &query);

    // These are only for Source::YouTube

    /// Searches YouTube for the current query
    void searchYouTube();
    /// Saves and watches a video or channel
    void openYouTube(const QString &id);

private:
    void themeChangedEvent() override;
    void scaleChangedEvent(float scale) override;
    /// Applies the chat font in the sidebar
    void updateFonts();
    void load();
    /// Reload the channels that might be offline
    void refreshChannels();
    /// Reload the live channels
    void refreshStreams();
    void loadFollowedChannels(const QString &userID);
    void loadFollowedStreams(const QString &userID);
    void loadWatchlist();
    void loadSearch();
    void loadDiscover();
    void loadYouTube();
    void loadYouTubeAvatars();
    /// The list shows results of a search instead of saved channels
    bool isSearchingYouTube() const;
    /// Whether clicking a channel that isn't known to be live opens it
    bool mayBeLive() const;
    void showYouTubeMenu(QPoint position, const QString &id);
    /// The current video of a channel if it's known
    QString watchTarget(const QString &channelLogin) const;
    /// Finishes one request started by loadWatchlist, loadSearch or loadDiscover
    void finishRequest(const std::vector<HelixStream> &streams,
                       const QString &error);
    void updateList();
    void updateStatus();
    void updateAvatar(const QString &login, const QPixmap &avatar);
    bool showsOffline() const;
    bool clickToWatch() const;
    void openChannelInNewTab(const QString &channelLogin);
    void openChannelInNewSplit(const QString &channelLogin);
    /// Selects the channel's chat if it's already open in a tab of the parent
    /// window, otherwise opens it in a new tab.
    void showChat(const QString &channelLogin);
    /// Shows the channel's chat and opens its stream
    void watchChannel(const QString &channelLogin);
    void showContextMenu(QPoint position);
    QString selectedChannel() const;

    struct {
        QLineEdit *search;
        QCheckBox *showOffline;
        QCheckBox *clickToWatch;
        QCheckBox *openOnStartup;
        QLabel *status;
        QStandardItemModel *model;
        ChannelListFilterModel *proxyModel;
        QTableView *list;
    } ui;

    ChannelDelegate *delegate{};

    const Source source;
    const bool compact;
    QString query;

    // Refresh live channels
    QTimer *refreshTimer{};
    // Refresh the complete followed-channel list every five minutes
    QTimer *channelsRefreshTimer{};
    // Wait for the user to stop typing before searching
    QTimer *searchTimer{};

    // The stream most recently opened by watchChannel. Used to make sure a
    // double click doesn't open the same stream twice.
    QString lastWatchedChannel;
    QElapsedTimer lastWatchedTimer;

    // Open tabs and splits in the window that contains this list
    Window *window{};
    WatchView *watchView{};

    // All of these use the login as the key

    // Display names of all channels including offline ones
    std::map<QString, QString> channels;
    // Pages collected so far for the current followed-channel request
    std::map<QString, QString> pendingChannels;
    // The last complete list of live channels
    std::map<QString, HelixStream> streams;
    // Live channels collected so far for the current request
    std::map<QString, HelixStream> pendingStreams;

    // Cancels the followed-channel request when replaced or destroyed
    ScopedCancellationToken channelsToken;
    // Cancels the followed-streams request when replaced or destroyed
    ScopedCancellationToken streamsToken;
    // Identifies the current request for live channels, so that results of
    // requests without a token can be ignored if they're outdated
    int requestID{};
    // Number of responses the current request is waiting for
    int pendingRequests{};

    // Error from the latest followed-channel request
    QString channelsError;
    // Error from the latest request for live channels
    QString streamsError;

    // Shows results of this search instead of saved channels on YouTube
    QString youtubeSearch;

    bool loadingChannels{};
    bool loadingStreams{};
};

}  // namespace chatterino
