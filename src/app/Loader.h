
#pragma once

#include "core/shell/ShellCli.h"

#include <QQmlApplicationEngine>
#include <QString>
#include <QStringList>

#include <functional>

namespace FFChan {

// Prepare settings (create config file with defaults if missing).
// Returns true if a config file existed prior to this call.
bool prepareSettings(const QString &cfgPath);

// macOS: Finder delivers double-clicked files and "Open With" to the *running*
// process through QFileOpenEvent instead of argv (QApplication::event). The
// application class calls dispatchFileOpen() for each path. Until the engine has
// installed its handler the paths are queued and then folded into the startup
// request, so a launch that carries files loses nothing either way.
void dispatchFileOpen(const QStringList &paths);
void setFileOpenHandler(std::function<void(const QStringList &)> handler);
QStringList takePendingFileOpens();

// Initialize engine with all context properties, load QML, and run event loop.
// |request| carries the files / quick action / hidden start from the command
// line (Windows context menu, autostart, `FFChan file.mp4`).
// Returns the application exit code.
int initializeAndRunEngine(const ShellCli::Request &request = {});

// Ask the already-running instance (same config directory) to raise its window
// and open |request|'s files. Returns true when the request was delivered.
bool requestRunningInstance(const ShellCli::Request &request);

// Show a styled QML dialog informing the user that FFChan is already running.
int runSingleInstanceDialog();

} // namespace FFChan
