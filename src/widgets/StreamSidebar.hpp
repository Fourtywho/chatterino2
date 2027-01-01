// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "controllers/notifications/AlertCenter.hpp"
#include "widgets/BaseWidget.hpp"

#include <vector>

class QLineEdit;
class QTabWidget;
class QToolButton;

namespace chatterino {

class ChannelList;
class WatchView;
class Window;

/// Tabs with followed channels, the watchlist, suggestions and YouTube as well
/// as a search for all of Twitch and recent alerts
class StreamSidebar : public BaseWidget
{
    Q_OBJECT

public:
    StreamSidebar(Window *window, WatchView *watchView, QWidget *parent);

    void focusSearch();

private:
    void themeChangedEvent() override;
    void updateQuery();
    /// Opens a link or searches YouTube
    void submitQuery();
    void updateAlerts();
    void showAlerts();
    void openAlert(const AlertCenter::Alert &alert);
    void openWhispers();

    Window *mainWindow;
    WatchView *watchView;
    QLineEdit *search;
    QToolButton *alerts;
    QTabWidget *tabs;
    QWidget *results;
    ChannelList *youtube;
    /// All lists except the one for YouTube
    std::vector<ChannelList *> lists;
};

}  // namespace chatterino
