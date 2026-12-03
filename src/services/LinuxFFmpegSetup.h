#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace FFChan {

/**
 * @brief Linux-only FFmpeg environment diagnostics, package-manager installation,
 *        and DRM/VA-API configuration helper. Compiles as a harmless no-op stub
 *        on non-Linux platforms to keep cross-platform builds clean.
 */
class LinuxFFmpegSetup : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool supported READ supported CONSTANT)
  Q_PROPERTY(bool installing READ installing NOTIFY installingChanged)
  Q_PROPERTY(QString installStatus READ installStatus NOTIFY installStatusChanged)
  Q_PROPERTY(QString installLog READ installLog NOTIFY installLogChanged)

public:
  explicit LinuxFFmpegSetup(QObject *parent = nullptr);
  ~LinuxFFmpegSetup() override;

  bool supported() const;
  bool installing() const { return m_installing; }
  QString installStatus() const { return m_installStatus; }
  QString installLog() const { return m_installLog; }

  Q_INVOKABLE QVariantMap inspectEnvironment(const QString &currentFFmpegPath = QString()) const;
  Q_INVOKABLE bool startPackageInstall();
  Q_INVOKABLE bool startBinaryInstall(bool useChinaMirror = false);
  Q_INVOKABLE void cancelInstall();
  Q_INVOKABLE bool openInstallInTerminal();
  Q_INVOKABLE void copyToClipboard(const QString &text) const;
  Q_INVOKABLE void clearLog();

signals:
  void installingChanged();
  void installStatusChanged();
  void installLogChanged();
  void installFinished(bool success, const QString &message);

private:
  void setInstalling(bool installing);
  void setInstallStatus(const QString &status);
  void appendLog(const QString &chunk);

  QProcess *m_installProc = nullptr;
  bool m_installing = false;
  bool m_cancelRequested = false;
  QString m_installStatus = QStringLiteral("idle");
  QString m_installLog;
};

} // namespace FFChan
