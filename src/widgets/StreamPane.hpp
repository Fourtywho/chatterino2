// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "providers/twitch/eventsub/SubscriptionHandle.hpp"
#include "widgets/BaseWidget.hpp"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QPointer>

#include <deque>

class QComboBox;
class QJsonObject;
class QLabel;
class QLocalSocket;
class QProcess;
class QSlider;
class QStackedLayout;
class QTimer;
class QToolButton;

namespace chatterino {

class StreamTitleLabel;

/// Plays a stream from Twitch or YouTube inside of this widget.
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
    /// Name to show to the user
    QString displayName() const;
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
    Q_SIGNAL void channelChanged(const QString &displayName);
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
    void readStreamlinkLog(bool finished);
    void setStatsVisible(bool visible);
    void requestStats();
    void showStats();
    QString raidStatus() const;
    /// Skips ahead or reloads if too much is buffered
    void checkBuffer(double seconds);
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
    void sendCommand(const QJsonArray &command, int requestID = 0);
    void sendMessage(const QJsonObject &message);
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
    /// Incomplete last line of the log
    QByteArray logLine_;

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

    QTimer *statsTimer_;
    /// Waits until mpv received the segment that was just downloaded
    QTimer *segmentTimer_;
    /// Properties of mpv with the same order as the requested ones
    QJsonArray stats_;
    /// Broadcast time of the end of the last downloaded segment
    double segmentEnd_ = 0;
    /// Recent differences between the time of the broadcast and mpv's time
    std::deque<double> broadcastOffsets_;

    /// Checks how much is buffered
    QTimer *bufferTimer_;
    bool paused_ = false;
    /// Number of consecutive checks with a too large buffer
    int largeBufferChecks_ = 0;
    /// Skipping ahead was tried already
    bool skippedAhead_ = false;
    QElapsedTimer lastCatchUp_;
    QElapsedTimer lastReload_;

    /// Name of the channel on YouTube
    QString channelName_;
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
        QToolButton *stats;
        QToolButton *reload;
        QToolButton *stop;
        QToolButton *mute;
        QSlider *volume;
    } ui_{};
};

}  // namespace chatterino
