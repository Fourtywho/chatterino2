// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/WatchView.hpp"

#include "Application.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "singletons/Settings.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/StreamPane.hpp"
#include "widgets/StreamWindow.hpp"

#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>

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
            row.player->listen();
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
            // Already watching this. This also handles double clicks.
            row.player->listen();
            return;
        }
    }

    auto &row = this->rows_.at(index);
    row.chat->setChannel(getApp()->getTwitch()->getOrAddChannel(channelLogin));
    updateChat(row);
    row.player->play(channelLogin);
    this->notifyChannels();
}

void WatchView::stopAll()
{
    for (const auto &row : this->rows_)
    {
        row.player->stop();
    }
}

void WatchView::notifyChannels()
{
    QStringList channels;
    for (const auto &row : this->rows_)
    {
        if (!row.player->channel().isEmpty())
        {
            channels.append(row.player->channel());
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
        row.splitter->setSizes(
            {std::max(row.splitter->width() - chatWidth, 1), chatWidth});
    }
}

void WatchView::addRow()
{
    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    auto *player = new StreamPane(splitter);
    auto *chat = new Split(splitter);
    // By default, a split can't be smaller than its size hint
    chat->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    splitter->addWidget(player);
    splitter->addWidget(chat);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 0);
    chat->hide();

    this->splitter_->addWidget(splitter);
    this->rows_.push_back({
        .splitter = splitter,
        .player = player,
        .chat = chat,
    });

    QObject::connect(splitter, &QSplitter::splitterMoved, this, [splitter] {
        getSettings()->watchLayoutChatWidth = splitter->sizes().at(1);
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

    const bool wasMuted = it->player->isMuted();
    it->player->stop();
    it->splitter->hide();
    it->splitter->deleteLater();
    this->rows_.erase(it);
    this->notifyChannels();
    if (!wasMuted)
    {
        this->rows_.front().player->listen();
    }
    this->updateRows();
}

void WatchView::updateRows()
{
    for (size_t i = 0; i < this->rows_.size(); ++i)
    {
        this->rows_[i].player->setButtons({
            .window = i == 0,
            .tabs = i == 0 && this->hasTabs_,
            .close = this->rows_.size() > 1,
        });
    }
}

}  // namespace chatterino
