#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace FFChan {

class DocumentService : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString libreOfficePath READ libreOfficePath NOTIFY enginesChanged)
  Q_PROPERTY(QString pandocPath READ pandocPath NOTIFY enginesChanged)
  Q_PROPERTY(bool hasLibreOffice READ hasLibreOffice NOTIFY enginesChanged)
  Q_PROPERTY(bool hasPandoc READ hasPandoc NOTIFY enginesChanged)
  Q_PROPERTY(bool hasPdfRender READ hasPdfRender NOTIFY enginesChanged)

public:
  explicit DocumentService(QObject *parent = nullptr);

  QString libreOfficePath() const { return m_libreOfficePath; }
  QString pandocPath() const { return m_pandocPath; }
  bool hasLibreOffice() const { return !m_libreOfficePath.isEmpty(); }
  bool hasPandoc() const { return !m_pandocPath.isEmpty(); }
  bool hasPdfRender() const;

  Q_INVOKABLE void detectEngines();
  Q_INVOKABLE QStringList allTargetFormats() const;
  Q_INVOKABLE QStringList supportedInputExtensions() const;
  Q_INVOKABLE QStringList compatibleTargets(const QString &inputPathOrExt) const;
  Q_INVOKABLE bool isImageTarget(const QString &targetExt) const;
  Q_INVOKABLE QString readTextPreview(const QString &filePath, int maxChars = 6000) const;
  Q_INVOKABLE QVariantMap previewDocument(const QString &filePath,
                                          int pageIndex = 0,
                                          int maxChars = 16000) const;
  Q_INVOKABLE QString suggestOutputPath(const QString &inputPath, const QString &targetExt) const;
  Q_INVOKABLE QVariantMap convertDocument(const QString &inputPath,
                                          const QString &outputPath,
                                          const QVariantMap &opts = {}) const;

signals:
  void enginesChanged();

private:
  bool tryNativeConvert(const QString &inPath,
                        const QString &inExt,
                        const QString &outPath,
                        const QString &outExt,
                        QString &errorOut) const;
  bool tryRenderPdfToImages(const QString &pdfPath,
                            const QString &outPath,
                            const QString &imgFormat,
                            int dpi,
                            bool stitchLongImage,
                            QString &errorOut) const;
  bool tryPandocConvert(const QString &inPath,
                        const QString &outPath,
                        QString &errorOut) const;
  bool tryLibreOfficeConvert(const QString &inPath,
                             const QString &outPath,
                             const QString &outExt,
                             QString &errorOut) const;

  QString m_libreOfficePath;
  QString m_pandocPath;
  QString m_pdftoppmPath;
};

} // namespace FFChan
