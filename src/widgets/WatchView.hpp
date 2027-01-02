// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BaseWidget.hpp"

#include <QPointer>

#include <vector>

class QSplitter;

namespace chatterino {

class Split;
class StreamDropOverlay;
class StreamPane;
class StreamPopout;
class Window;

/// One or two streams stacked on top of each other, each with its chat on the
/// right. These chats aren't part of the window's tabs.
class WatchView : public BaseWidget
{
    Q_OBJECT

public:
    /// @param mainWindow New windows are opened for this window
    /// @param hasTabs Show a button to toggle the window's tabs
    WatchView(Window *mainWindow, bool hasTabs, QWidget *parent);

    ~WatchView() override;
    WatchView(const WatchView &) = delete;
    WatchView(WatchView &&) = delete;
    WatchView &operator=(const WatchView &) = delete;
    WatchView &operator=(WatchView &&) = delete;

    /// Show this channel in the first row
    void watch(const QString &channelLogin);
    /// Show this channel in the second row, adding it if necessary
    void watchSecond(const QString &channelLogin);

    /// Shows where a stream can be dropped in all windows. Must be called with
    /// false once the user stopped dragging.
    static void setDropZonesVisible(bool visible);

    /// Stops all streams and closes their own windows
    void stopAll();

    Q_SIGNAL void channelsChanged(const QStringList &channels);
    Q_SIGNAL void toggleSidebarRequested();
    Q_SIGNAL void toggleTabsRequested();

private:
    struct Row {
        QSplitter *splitter;
        StreamPane *player;
        Split *chat;
        /// Shown instead of the player while it's in its own window
        QWidget *placeholder;
        StreamPopout *popout = nullptr;
        /// Chat is hidden until a channel is opened
        bool chatHidden = false;
    };

    void addRow();
    void removeRow(StreamPane *player);
    void popOut(Row &row);
    void popIn(Row &row);
    void showDropZones();
    void showIn(size_t index, const QString &channelLogin);
    void notifyChannels();
    void updateRows();
    /// Shows or hides the chat of this row
    static void updateChat(const Row &row);

    Window *mainWindow_;
    bool hasTabs_;
    QSplitter *splitter_;
    std::vector<Row> rows_;
    QPointer<StreamDropOverlay> dropOverlay_;
};

}  // namespace chatterino
