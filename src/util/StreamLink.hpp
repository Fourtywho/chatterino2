// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QString>
#include <QStringList>

#include <stdexcept>
#include <string>

namespace chatterino {

class Exception : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

#ifdef Q_OS_WIN
constexpr inline QStringView STREAMLINK_BINARY_NAME = u"streamlink.exe";
#else
constexpr inline QStringView STREAMLINK_BINARY_NAME = u"streamlink";
#endif

// Open streamlink for given url, quality and extra arguments
// the "Additional arguments" are fetched and added at the beginning of the
// streamlink call
void openStreamlink(const QString &url, const QString &quality,
                    QStringList extraArguments = QStringList());

// Start opening streamlink for the given channel or url, reading settings like quality
// from settings and opening a quality dialog if the quality is "Choose"
void openStreamlinkForChannelOrUrl(const QString &channelOrUrl);

/// Path of the Streamlink executable, respecting the custom path setting
QString getStreamlinkPath();

/// Finds mpv using the path from the settings, PATH, or common install locations.
/// Returns an empty string if it isn't found.
QString findMpv();

/// Streamlink arguments that open the channel with the preferred quality and the
/// user's additional options. "Choose" is treated as "Source".
///
/// @param quality Overrides the preferred quality unless empty. If a stream
///                doesn't have it, the next lower resolution is used.
QStringList getStreamlinkArguments(const QString &channelLogin,
                                   const QString &quality);

}  // namespace chatterino
