
#pragma once

#include <QQmlApplicationEngine>
#include <QSettings>
#include <QString>

namespace FFChan {

// Prepare settings (create config file with defaults if missing).
// Returns true if a config file existed prior to this call.
bool prepareSettings(const QString &cfgPath);

// Initialize engine with all context properties, load QML, and run event loop.
// Returns the application exit code.
int initializeAndRunEngine();

// Ask the already-running instance (same config directory) to raise its window.
// Returns true when the activation request was delivered to the running instance.
bool activateRunningInstance();

// Show a styled QML dialog informing the user that FFChan is already running.
int runSingleInstanceDialog();

} // namespace FFChan
