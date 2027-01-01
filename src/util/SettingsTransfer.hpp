// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QString>

/// Export and import of all settings, the window layout and the watchlists
namespace chatterino::transfer {

/// Returns an error message or an empty string
QString exportTo(const QString &path);

struct Preview {
    QString error;
    QString version;
    QString watchlist;
    QString youtubeChannels;
};
Preview open(const QString &path);

/// Adds the channels to the current watchlists. Returns how many were added.
int importWatchlists(const Preview &preview);

/// Imports everything the next time Chatterino starts. Returns an error message
/// or an empty string.
QString importOnNextStart(const QString &path);

/// Must be called before the settings are loaded
void applyPendingImport(const QString &settingsDirectory);

/// Start Chatterino again after it exited
void requestRestart();
bool isRestartRequested();

}  // namespace chatterino::transfer
