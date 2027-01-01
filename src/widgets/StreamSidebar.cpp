// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/StreamSidebar.hpp"

#include "widgets/ChannelList.hpp"

#include <QLabel>
#include <QLineEdit>
#include <QSplitter>
#include <QTabWidget>
#include <QVBoxLayout>

namespace chatterino {

StreamSidebar::StreamSidebar(Window *window, WatchView *watchView,
                             QWidget *parent)
    : BaseWidget(parent)
    , search(new QLineEdit)
{
    using Source = ChannelList::Source;

    this->search->setPlaceholderText("Search Twitch");
    this->search->setClearButtonEnabled(true);

    auto *splitter = new QSplitter(Qt::Vertical);
    splitter->setChildrenCollapsible(false);

    auto *tabs = new QTabWidget;
    tabs->setDocumentMode(true);
    tabs->setUsesScrollButtons(false);
    for (const auto &[source, name] :
         {std::pair{Source::Following, "Following"},
          std::pair{Source::Watchlist, "Watchlist"},
          std::pair{Source::Discover, "Discover"}})
    {
        auto *list = new ChannelList(source, window, watchView, tabs, true);
        tabs->addTab(list, name);
        this->lists.push_back(list);
    }
    splitter->addWidget(tabs);

    auto *results = new QWidget;
    auto *resultsList =
        new ChannelList(Source::Search, window, watchView, results, true);
    this->lists.push_back(resultsList);
    auto *resultsLayout = new QVBoxLayout(results);
    resultsLayout->setContentsMargins(0, 4, 0, 0);
    resultsLayout->addWidget(new QLabel("All of Twitch"));
    resultsLayout->addWidget(resultsList, 1);
    results->hide();
    splitter->addWidget(results);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(this->search);
    layout->addWidget(splitter, 1);

    QObject::connect(this->search, &QLineEdit::textChanged, this,
                     [this, results](const QString &query) {
                         results->setVisible(!query.trimmed().isEmpty());
                         for (auto *list : this->lists)
                         {
                             list->setQuery(query);
                         }
                     });
}

void StreamSidebar::focusSearch()
{
    this->search->setFocus();
    this->search->selectAll();
}

}  // namespace chatterino
