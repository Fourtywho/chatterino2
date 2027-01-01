// SPDX-FileCopyrightText: 2016 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BaseWindow.hpp"

#include <pajlada/settings/setting.hpp>
#include <pajlada/signals/signal.hpp>
#include <pajlada/signals/signalholder.hpp>

class QSplitter;

namespace chatterino {

class LabelButton;
class Theme;
class UpdateDialog;
class SplitNotebook;
class Channel;
class SvgButton;
class StreamSidebar;
class WatchView;

/**
 * @exposeenum c2.WindowType
 */
enum class WindowType { Main, Popup, Attached };

class Window : public BaseWindow
{
    Q_OBJECT

public:
    explicit Window(WindowType type, QWidget *parent);

    WindowType getType();
    SplitNotebook &getNotebook();
    void showFollowedChannels();
    /// Returns nullptr if this window doesn't use the watch layout
    WatchView *getWatchView() const;
    /// Makes sure the notebook is visible if this window uses the watch layout
    void showTabs();

    void setPopupID(size_t id);
    std::optional<size_t> popupID() const;

    pajlada::Signals::NoArgSignal closed;

protected:
    void closeEvent(QCloseEvent *event) override;
    bool event(QEvent *event) override;
    void themeChangedEvent() override;

private:
    void addCustomTitlebarButtons();
    void addDebugStuff(
        std::map<QString, std::function<QString(std::vector<QString>)>>
            &actions);
    void addShortcuts() override;
    void addLayout();
    void onAccountSelected();
    void addMenuBar();

    WindowType type_;

    SplitNotebook *notebook_;
    // These only exist in the main window if the watch layout is enabled
    QSplitter *watchSplitter_ = nullptr;
    StreamSidebar *sidebar_ = nullptr;
    WatchView *watchView_ = nullptr;
    LabelButton *userLabel_ = nullptr;
    std::shared_ptr<UpdateDialog> updateDialogHandle_;

    pajlada::Signals::SignalHolder signalHolder_;

    // this is only used on Windows and only on the main window, for the one used otherwise, see SplitNotebook in Notebook.hpp
    SvgButton *streamerModeTitlebarIcon_ = nullptr;
    void updateStreamerModeIcon();

    std::optional<size_t> popupID_;

    friend class Notebook;
};

}  // namespace chatterino
