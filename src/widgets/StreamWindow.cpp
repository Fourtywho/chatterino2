// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/StreamWindow.hpp"

#include "widgets/StreamSidebar.hpp"
#include "widgets/WatchView.hpp"
#include "widgets/Window.hpp"

#include <QSplitter>
#include <QVBoxLayout>

namespace chatterino {

void StreamWindow::open(Window *mainWindow, const QString &channelLogin)
{
    auto *window = new StreamWindow(mainWindow, channelLogin);
    window->show();
    window->raise();
    window->activateWindow();
}

StreamWindow::StreamWindow(Window *mainWindow, const QString &channelLogin)
    : BaseWindow({BaseWindow::EnableCustomFrame, BaseWindow::DisableLayoutSave,
                  BaseWindow::ClearBuffersOnDpiChange})
{
    this->setAttribute(Qt::WA_DeleteOnClose);
    this->setWindowTitle("Streams");
    this->resize(int(1100 * this->scale()), int(600 * this->scale()));

    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    auto *watchView = new WatchView(mainWindow, false, splitter);
    auto *sidebar = new StreamSidebar(mainWindow, watchView, splitter);
    splitter->addWidget(sidebar);
    splitter->addWidget(watchView);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({240, 860});

    auto *layout = new QVBoxLayout(this->getLayoutContainer());
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(splitter);

    QObject::connect(watchView, &WatchView::toggleSidebarRequested, this,
                     [sidebar] {
                         sidebar->setVisible(sidebar->isHidden());
                     });
    QObject::connect(watchView, &WatchView::channelsChanged, this,
                     [this](const QStringList &channels) {
                         this->setWindowTitle(channels.isEmpty()
                                                  ? "Streams"
                                                  : channels.join(" + "));
                     });
    this->signalHolder_.managedConnect(mainWindow->closed, [this, watchView] {
        // Chatterino is about to exit, so don't rely on the destructor
        watchView->stopAll();
        this->close();
    });

    if (!channelLogin.isEmpty())
    {
        sidebar->hide();
        watchView->watch(channelLogin);
    }
}

}  // namespace chatterino
