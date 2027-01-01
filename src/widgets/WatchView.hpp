// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BaseWidget.hpp"

#include <vector>

class QSplitter;

namespace chatterino {

class Split;
class StreamPane;

/// One or two streams stacked on top of each other, each with its chat on the
/// right. These chats aren't part of the window's tabs.
class WatchView : public BaseWidget
{
    Q_OBJECT

public:
    explicit WatchView(QWidget *parent);

    /// Show this channel in the first row
    void watch(const QString &channelLogin);
    /// Show this channel in the second row, adding it if necessary
    void watchSecond(const QString &channelLogin);

    Q_SIGNAL void toggleSidebarRequested();
    Q_SIGNAL void toggleTabsRequested();

private:
    struct Row {
        QSplitter *splitter;
        StreamPane *player;
        Split *chat;
        /// Chat is hidden until a channel is opened
        bool chatHidden = false;
    };

    void addRow();
    void removeRow(StreamPane *player);
    void showIn(size_t index, const QString &channelLogin);
    /// Only play audio of this stream
    void listenTo(StreamPane *player);
    void updateRows();
    /// Shows or hides the chat of this row
    static void updateChat(const Row &row);

    QSplitter *splitter_;
    std::vector<Row> rows_;
};

}  // namespace chatterino
