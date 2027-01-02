// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/WatchView.hpp"

#include "Application.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "providers/youtube/YouTube.hpp"
#include "providers/youtube/YouTubeChat.hpp"
#include "singletons/Settings.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/StreamDropOverlay.hpp"
#include "widgets/StreamPane.hpp"
#include "widgets/StreamPopout.hpp"
#include "widgets/StreamWindow.hpp"
#include "widgets/Window.hpp"

#include <QLabel>
#include <QPointer>
#include <QSplitter>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

namespace {

using namespace chatterino;

std::vector<WatchView *> &allViews()
{
    static std::vector<WatchView *> views;
    return views;
}

}  // namespace

namespace chatterino {

WatchView::WatchView(Window *mainWindow, bool hasTabs, QWidget *parent)
    : BaseWidget(parent)
    , mainWindow_(mainWindow)
    , hasTabs_(hasTabs)
    , splitter_(new QSplitter(Qt::Vertical))
{
    this->splitter_->setChildrenCollapsible(false);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(this->splitter_);

    this->addRow();
    this->updateRows();
    allViews().push_back(this);

    this->signalHolder_.managedConnect(mainWindow->closed, [this] {
        // Chatterino is about to exit, so don't rely on the destructor
        this->stopAll();
    });
}

WatchView::~WatchView()
{
    std::erase(allViews(), this);
    for (const auto &row : this->rows_)
    {
        // This isn't a child of this widget
        delete row.popout;
    }
}

void WatchView::setDropZonesVisible(bool visible)
{
    for (auto *view : allViews())
    {
        if (view->dropOverlay_ != nullptr)
        {
            view->dropOverlay_->hide();
            view->dropOverlay_->deleteLater();
            view->dropOverlay_ = nullptr;
        }
        if (visible && view->isVisible() && !view->window()->isMinimized())
        {
            view->showDropZones();
        }
    }
}

void WatchView::showDropZones()
{
    // Starting a stream while dropping would block the drag, so do it later
    const auto later = [this](auto callback) {
        return [this, callback](const QString &channel) {
            QMetaObject::invokeMethod(
                this,
                [callback, channel] {
                    callback(channel);
                },
                Qt::QueuedConnection);
        };
    };

    std::vector<StreamDropOverlay::Zone> zones;
    const bool isPlaying = this->rows_.front().player->isPlaying();
    if (this->rows_.size() == 1 && isPlaying)
    {
        const int height = this->height() * 3 / 5;
        zones.push_back({
            .rect = QRect(0, 0, this->width(), height),
            .text = "Replace " + this->rows_.front().player->displayName(),
            .onDrop = later([this](const QString &channel) {
                this->watch(channel);
            }),
        });
        zones.push_back({
            .rect = QRect(0, height, this->width(), this->height() - height),
            .text = "Add as second stream",
            .onDrop = later([this](const QString &channel) {
                this->watchSecond(channel);
            }),
        });
    }
    else
    {
        for (const auto &row : this->rows_)
        {
            zones.push_back({
                .rect = QRect(row.splitter->mapTo(this, QPoint(0, 0)),
                              row.splitter->size()),
                .text = row.player->isPlaying()
                            ? "Replace " + row.player->displayName()
                            : QString("Watch here"),
                .onDrop = later([this,
                                 player = row.player](const QString &channel) {
                    const auto it =
                        std::ranges::find(this->rows_, player, &Row::player);
                    if (it != this->rows_.end())
                    {
                        this->showIn(size_t(it - this->rows_.begin()), channel);
                    }
                }),
            });
        }
    }
    this->dropOverlay_ = new StreamDropOverlay(this, std::move(zones));
    this->dropOverlay_->show();
}

void WatchView::watch(const QString &channelLogin)
{
    this->showIn(0, channelLogin);
}

void WatchView::watchSecond(const QString &channelLogin)
{
    if (!this->rows_.front().player->isPlaying())
    {
        // There's no first stream yet
        this->showIn(0, channelLogin);
        return;
    }

    for (const auto &row : this->rows_)
    {
        if (row.player->isPlaying() && row.player->channel() == channelLogin)
        {
            return;
        }
    }

    if (this->rows_.size() < 2)
    {
        this->addRow();
        this->rows_.back().player->setMuted(true);
        this->updateRows();
        const int half = std::max(this->splitter_->height() / 2, 1);
        this->splitter_->setSizes({half, half});
    }
    this->showIn(1, channelLogin);
}

void WatchView::showIn(size_t index, const QString &channelLogin)
{
    for (const auto &row : this->rows_)
    {
        if (row.player->isPlaying() && row.player->channel() == channelLogin)
        {
            // This also handles double clicks
            return;
        }
    }

    auto &row = this->rows_.at(index);
    if (youtube::isYouTube(channelLogin))
    {
        row.chat->setChannel(ChannelPtr(std::make_shared<YouTubeChat>(
            channelLogin, [player = QPointer(row.player),
                           chat = QPointer(row.chat), channelLogin] {
                return player != nullptr && chat != nullptr &&
                       player->isPlaying() &&
                       player->channel() == channelLogin && chat->isVisible();
            })));
    }
    else
    {
        row.chat->setChannel(
            getApp()->getTwitch()->getOrAddChannel(channelLogin));
    }
    updateChat(row);
    row.player->play(channelLogin);
    this->notifyChannels();
}

void WatchView::stopAll()
{
    for (auto &row : this->rows_)
    {
        row.player->stop();
        if (row.popout != nullptr)
        {
            row.popout->close();
        }
    }
}

void WatchView::notifyChannels()
{
    QStringList channels;
    for (const auto &row : this->rows_)
    {
        if (!row.player->channel().isEmpty())
        {
            channels.append(row.player->displayName());
        }
    }
    this->channelsChanged(channels);
}

void WatchView::updateChat(const Row &row)
{
    const bool show = !row.chatHidden;
    if (row.chat->isHidden() != show)
    {
        return;
    }

    row.chat->setVisible(show);
    if (show)
    {
        const int chatWidth = getSettings()->watchLayoutChatWidth;
        if (row.popout == nullptr)
        {
            row.splitter->setSizes(
                {std::max(row.splitter->width() - chatWidth, 1), 0, chatWidth});
        }
        else
        {
            // Chat gets all the space the video doesn't need. The player isn't
            // in this splitter right now.
            row.splitter->setSizes({1, std::max(row.splitter->width() - 1, 1)});
        }
    }
}

void WatchView::popOut(Row &row)
{
    if (row.popout != nullptr)
    {
        return;
    }

    auto *player = row.player;
    row.popout = new StreamPopout(player);
    QObject::connect(row.popout, &StreamPopout::closed, this, [this, player] {
        const auto it = std::ranges::find(this->rows_, player, &Row::player);
        if (it != this->rows_.end())
        {
            this->popIn(*it);
        }
    });
    this->updateRows();
    row.popout->show();
    player->show();
    player->windowChanged();

    row.placeholder->show();
    row.splitter->setStretchFactor(0, 0);
    row.splitter->setStretchFactor(1, 1);
    row.chat->hide();
    updateChat(row);
}

void WatchView::popIn(Row &row)
{
    if (row.popout == nullptr)
    {
        return;
    }

    row.splitter->insertWidget(0, row.player);
    row.splitter->setStretchFactor(0, 1);
    row.splitter->setStretchFactor(1, 0);
    row.splitter->setStretchFactor(2, 0);
    row.placeholder->hide();
    row.player->show();
    row.player->windowChanged();

    row.popout->hide();
    row.popout->deleteLater();
    row.popout = nullptr;

    this->updateRows();
    row.chat->hide();
    updateChat(row);
}

void WatchView::addRow()
{
    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    auto *player = new StreamPane(splitter);
    auto *chat = new Split(splitter);
    // By default, a split can't be smaller than its size hint
    chat->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *placeholder = new QWidget(splitter);
    splitter->addWidget(player);
    splitter->addWidget(placeholder);
    splitter->addWidget(chat);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 0);
    splitter->setStretchFactor(2, 0);
    placeholder->hide();
    chat->hide();

    const auto addButton = [](QBoxLayout *layout, const QString &text) {
        auto *button = new QToolButton;
        button->setText(text);
        button->setFocusPolicy(Qt::NoFocus);
        layout->addWidget(button, 0, Qt::AlignHCenter);
        return button;
    };
    auto *placeholderLayout = new QVBoxLayout(placeholder);
    placeholderLayout->addStretch(1);
    placeholderLayout->addWidget(new QLabel("Video is in its own window"), 0,
                                 Qt::AlignHCenter);
    QObject::connect(addButton(placeholderLayout, "Pop in"),
                     &QToolButton::clicked, player, &StreamPane::popRequested);
    placeholderLayout->addStretch(1);
    QObject::connect(addButton(placeholderLayout, "List"),
                     &QToolButton::clicked, player,
                     &StreamPane::toggleSidebarRequested);
    if (this->hasTabs_)
    {
        QObject::connect(addButton(placeholderLayout, "Tabs"),
                         &QToolButton::clicked, player,
                         &StreamPane::toggleTabsRequested);
    }

    this->splitter_->addWidget(splitter);
    this->rows_.push_back({
        .splitter = splitter,
        .player = player,
        .chat = chat,
        .placeholder = placeholder,
    });

    QObject::connect(
        splitter, &QSplitter::splitterMoved, this, [splitter, placeholder] {
            if (placeholder->isHidden())
            {
                getSettings()->watchLayoutChatWidth = splitter->sizes().at(2);
            }
        });
    QObject::connect(player, &StreamPane::popRequested, this, [this, player] {
        const auto it = std::ranges::find(this->rows_, player, &Row::player);
        if (it == this->rows_.end())
        {
            return;
        }
        if (it->popout == nullptr)
        {
            this->popOut(*it);
        }
        else
        {
            this->popIn(*it);
        }
    });
    const auto toggleChat = [this, player] {
        for (auto &row : this->rows_)
        {
            if (row.player == player)
            {
                row.chatHidden = !row.chatHidden;
                updateChat(row);
            }
        }
    };
    QObject::connect(player, &StreamPane::toggleChatRequested, this,
                     toggleChat);
    QObject::connect(player, &StreamPane::toggleSidebarRequested, this,
                     &WatchView::toggleSidebarRequested);
    QObject::connect(player, &StreamPane::toggleTabsRequested, this,
                     &WatchView::toggleTabsRequested);
    // The name might be loaded later
    QObject::connect(player, &StreamPane::channelChanged, this,
                     &WatchView::notifyChannels);
    QObject::connect(
        player, &StreamPane::raidFollowed, this,
        [this, player](const QString &channelLogin) {
            const auto it =
                std::ranges::find(this->rows_, player, &Row::player);
            if (it != this->rows_.end())
            {
                this->showIn(size_t(it - this->rows_.begin()), channelLogin);
            }
        });
    QObject::connect(player, &StreamPane::newWindowRequested, this, [this] {
        StreamWindow::open(this->mainWindow_, {});
    });
    // Wait until the button's click handler is done before deleting the button
    QObject::connect(
        player, &StreamPane::closeRequested, this,
        [this, player] {
            this->removeRow(player);
        },
        Qt::QueuedConnection);

    // There's no container handling "Close" in the menu of this chat
    this->signalHolder_.managedConnect(chat->actionRequested,
                                       [toggleChat](Split::Action action) {
                                           if (action == Split::Action::Delete)
                                           {
                                               toggleChat();
                                           }
                                       });
}

void WatchView::removeRow(StreamPane *player)
{
    const auto it = std::ranges::find(this->rows_, player, &Row::player);
    if (it == this->rows_.end() || this->rows_.size() < 2)
    {
        return;
    }

    this->popIn(*it);
    const bool wasMuted = it->player->isMuted();
    it->player->stop();
    it->splitter->hide();
    it->splitter->deleteLater();
    this->rows_.erase(it);
    this->notifyChannels();
    if (!wasMuted)
    {
        this->rows_.front().player->setMuted(false);
    }
    this->updateRows();
}

void WatchView::updateRows()
{
    for (size_t i = 0; i < this->rows_.size(); ++i)
    {
        const bool popped = this->rows_[i].popout != nullptr;
        this->rows_[i].player->setButtons({
            .window = i == 0 && !popped,
            .tabs = i == 0 && !popped && this->hasTabs_,
            .close = this->rows_.size() > 1,
            .popped = popped,
        });
    }
}

}  // namespace chatterino
