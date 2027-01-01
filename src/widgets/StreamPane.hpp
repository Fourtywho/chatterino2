// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "providers/twitch/eventsub/SubscriptionHandle.hpp"
#include "widgets/BaseWidget.hpp"

#include <QPointer>

class QComboBox;
class QJsonArray;
class QLabel;
class QLocalSocket;
class QProcess;
class QSlider;
class QStackedLayout;
class QTimer;
class QToolButton;

namespace chatterino {

class StreamTitleLabel;

/// Plays a Twitch stream inside of this widget.
///
/// Streamlink downloads the stream and pipes it to mpv, which renders into a
/// native child window.
class StreamPane : public BaseWidget
{
    Q_OBJECT

public:
    explicit StreamPane(QWidget *parent);
    ~StreamPane() override;
    StreamPane(const StreamPane &) = delete;
    StreamPane(StreamPane &&) = delete;
    StreamPane &operator=(const StreamPane &) = delete;
    StreamPane &operator=(StreamPane &&) = delete;

    void play(const QString &channelLogin);
    void stop();

    /// The last played channel
    QString channel() const;
    bool isPlaying() const;

    bool isMuted() const;
    void setMuted(bool muted);
    /// Unmutes this stream and mutes the streams in all other panes
    void listenOnly();

    /// Must be called after moving this pane to a different window
    void windowChanged();

    struct Buttons {
        /// Buttons for the whole window
        bool window;
        bool tabs;
        bool close;
        /// This pane is in its own window
        bool popped;
    };
    void setButtons(Buttons buttons);

    /// The channel raided another one that should be opened in this pane
    Q_SIGNAL void raidFollowed(const QString &channelLogin);
    Q_SIGNAL void channelChanged(const QString &channelLogin);
    /// Move this pane to its own window or back
    Q_SIGNAL void popRequested();
    Q_SIGNAL void onTopToggled(bool onTop);
    Q_SIGNAL void closeRequested();
    Q_SIGNAL void newWindowRequested();
    Q_SIGNAL void toggleSidebarRequested();
    Q_SIGNAL void toggleTabsRequested();
    Q_SIGNAL void toggleChatRequested();

protected:
    void wheelEvent(QWheelEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void themeChangedEvent() override;
    /// Changes the volume because of a turned mouse wheel
    void scrollVolume(int angleDelta);
    void readPlayerMessages();
    void updateIcons();
    void updateMuted();
    void updateTitle();
    void onRaid(const QString &fromUserID, const QString &toLogin,
                const QString &toName);
    void followRaid();
    /// Stay on the current channel
    void cancelRaid();
    /// Requests the stream's title and start time
    void loadStreamInfo();
    /// Reads the available and opened quality from Streamlink's log
    void updateQualities();
    /// Ends both processes without showing a message
    void stopProcesses();
    void showMessage(const QString &message, bool showBrowserButton = false);
    void sendCommand(const QJsonArray &command);
    void connectToPlayer();

    QString channel_;
    QString ipcName_;
    /// Quality selected by the user. Empty to use the one from the settings.
    QString quality_;
    bool muted_ = false;
    /// Part of a mouse wheel step that hasn't been used yet. High resolution
    /// mice and touchpads send fractions of a step.
    int wheelDelta_ = 0;
    bool scrollingVolume_ = false;
    /// End of Streamlink's log for the current stream
    QString log_;

    /// The window mpv renders into
    WId playerWindow_ = 0;
    QPointer<QProcess> streamlink_;
    QPointer<QProcess> mpv_;
    QLocalSocket *ipc_;
    QTimer *ipcTimer_;
    /// Updates the title and uptime
    QTimer *infoTimer_;

    /// ID of the channel whose raids we're subscribed to
    QString raidSourceID_;
    eventsub::SubscriptionHandle raidSubscription_;
    /// Channel that's opened once raidTimer_ finishes
    QString raidTarget_;
    QTimer *raidTimer_;
    /// Stops waiting for a raid after a stream ended
    QTimer *raidExpiryTimer_;

    QString streamTitle_;
    QString streamStartedAt_;

    struct {
        QStackedLayout *stack;
        QWidget *video;
        QWidget *messagePage;
        QLabel *message;
        QToolButton *openBrowser;
        StreamTitleLabel *title;
        QComboBox *quality;
        QToolButton *list;
        QToolButton *newWindow;
        QToolButton *tabs;
        QToolButton *close;
        QToolButton *chat;
        QToolButton *pop;
        QToolButton *onTop;
        QToolButton *stay;
        QToolButton *reload;
        QToolButton *stop;
        QToolButton *mute;
        QSlider *volume;
    } ui_{};
};

}  // namespace chatterino
