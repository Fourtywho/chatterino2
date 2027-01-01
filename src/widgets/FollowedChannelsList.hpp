// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "providers/twitch/api/Helix.hpp"
#include "util/CancellationToken.hpp"
#include "widgets/BaseWidget.hpp"

#include <QElapsedTimer>

#include <map>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPoint;
class QStandardItemModel;
class QTableView;
class QTimer;

namespace chatterino {

class FollowedChannelsFilterModel;
class Window;

/// Searchable list of the current user's followed channels. Used by the docked
/// panel in the main window and by FollowedChannelsWindow.
class FollowedChannelsList : public BaseWidget
{
    Q_OBJECT

public:
    /// @param compact Only show the channel and viewer columns. The title and
    ///                category are shown in a tooltip.
    FollowedChannelsList(Window *window, QWidget *parent, bool compact);

    void focusSearch();

private:
    void themeChangedEvent() override;
    void load();
    void loadFollowedChannels(const QString &userID);
    void loadFollowedStreams(const QString &userID);
    void updateList();
    void updateStatus();
    void openChannelInNewTab(const QString &channelLogin);
    void openChannelInNewSplit(const QString &channelLogin);
    /// Selects the channel's chat if it's already open in the parent window,
    /// otherwise opens it in a new tab.
    void showChat(const QString &channelLogin);
    /// Shows the channel's chat and opens its stream in Streamlink.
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
        FollowedChannelsFilterModel *proxyModel;
        QTableView *list;
    } ui;

    // Refresh followed live channels every minute
    QTimer *refreshTimer{};
    // Refresh the complete followed-channel list every five minutes
    QTimer *followedChannelsRefreshTimer{};

    // The stream most recently opened by watchChannel. Used to make sure a
    // double click doesn't open the same stream twice.
    QString lastWatchedChannel;
    QElapsedTimer lastWatchedTimer;

    // Open tabs and splits in the window that opened this popup
    Window *window{};

    // The last complete followed-channel list
    std::map<QString, HelixFollowedChannel> followedChannels;
    // Pages collected so far for the current followed-channel request
    std::map<QString, HelixFollowedChannel> pendingFollowedChannels;

    // The last complete list of followed live channels
    std::map<QString, HelixStream> streams;
    // Pages collected so far for the current request for followed live channels
    std::map<QString, HelixStream> pendingStreams;

    // Cancels the followed-channel request when replaced or destroyed
    ScopedCancellationToken followedChannelsToken;
    // Cancels the request for followed live channels when replaced or destroyed
    ScopedCancellationToken streamsToken;

    // Error from the latest followed-channel request
    QString followedChannelsError;
    // Error from the latest request for followed live channels
    QString streamsError;

    // Whether a followed-channel request is in progress
    bool loadingFollowedChannels{};
    // Whether a request for followed live channels is in progress
    bool loadingStreams{};
};

}  // namespace chatterino
