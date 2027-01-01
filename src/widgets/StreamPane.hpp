// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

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

    struct Buttons {
        /// Buttons to toggle parts of the window
        bool window;
        bool close;
    };
    void setButtons(Buttons buttons);

    /// The user unmuted this stream
    Q_SIGNAL void unmuted();
    Q_SIGNAL void closeRequested();
    Q_SIGNAL void toggleSidebarRequested();
    Q_SIGNAL void toggleTabsRequested();
    Q_SIGNAL void toggleChatRequested();

private:
    void themeChangedEvent() override;
    void updateMuted();
    /// Reads the available and opened quality from Streamlink's log
    void updateQualities();
    /// Ends both processes without showing a message
    void stopProcesses();
    void showMessage(const QString &message);
    void sendCommand(const QJsonArray &command);
    void connectToPlayer();

    QString channel_;
    QString ipcName_;
    /// Quality selected by the user. Empty to use the one from the settings.
    QString quality_;
    bool muted_ = false;
    /// End of Streamlink's log for the current stream
    QString log_;

    QPointer<QProcess> streamlink_;
    QPointer<QProcess> mpv_;
    QLocalSocket *ipc_;
    QTimer *ipcTimer_;

    struct {
        QStackedLayout *stack;
        QWidget *video;
        QLabel *message;
        QLabel *title;
        QComboBox *quality;
        QToolButton *list;
        QToolButton *tabs;
        QToolButton *close;
        QToolButton *reload;
        QToolButton *stop;
        QToolButton *mute;
        QSlider *volume;
    } ui_{};
};

}  // namespace chatterino
