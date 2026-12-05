
#pragma once

#include "core/shell/ShellCli.h"

#include <QQmlApplicationEngine>
#include <QString>

namespace FFChan {

// Prepare settings (create config file with defaults if missing).
// Returns true if a config file existed prior to this call.
bool prepareSettings(const QString &cfgPath);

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
