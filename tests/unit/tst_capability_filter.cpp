// Capability-filter regressions for FFmpegService.
//
// The UI is only allowed to advertise encoders that the *local* FFmpeg build
// reports in `ffmpeg -encoders`.  This suite replaces FFmpeg with a tiny fake
// executable so those "not compiled in this build" paths are testable on any
// machine without rebuilding FFmpeg:
//   * a missing retro encoder must disappear from every container list;
//   * a missing libopencore_amrnb must hide both the 3GP AMR option and the
//     whole AMR output container;
//   * APV appears only when the decoder exists and a real apv_vulkan probe
//     succeeds (the fake build can make the probe fail on demand).
#include "support/ffchan_test.h"

#include "app/Settings.h"
#include "services/FFmpegService.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace FFChan;

namespace {

QStringList optionIds(const QVariantList &options) {
  QStringList ids;
  for (const QVariant &option : options) ids << option.toMap().value(QStringLiteral("id")).toString();
  return ids;
}

QStringList fakeEncoderLines(const QStringList &names) {
  QStringList lines;
  for (const QString &name : names) {
    const bool audio = name == QStringLiteral("aac") || name == QStringLiteral("libmp3lame") ||
                       name == QStringLiteral("libopus") || name == QStringLiteral("flac") ||
                       name == QStringLiteral("alac") || name == QStringLiteral("ac3") ||
                       name == QStringLiteral("eac3") || name == QStringLiteral("pcm_s16le") ||
                       name == QStringLiteral("pcm_u8") || name == QStringLiteral("adpcm_ms") ||
                       name == QStringLiteral("wmav1") || name == QStringLiteral("wmav2") ||
                       name == QStringLiteral("nellymoser") || name == QStringLiteral("libgsm") ||
                       name == QStringLiteral("real_144") ||
                       name == QStringLiteral("adpcm_ima_amv") ||
                       name == QStringLiteral("libopencore_amrnb");
    lines << QStringLiteral(" %1..... %2").arg(audio ? QStringLiteral("A") : QStringLiteral("V"), name);
  }
  return lines;
}

}  // namespace

class TestCapabilityFilter : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanupTestCase();

  void missingEncodersAreHiddenEverywhere();
  void amrContainerDisappearsWithoutEncoder();
  void apvOutputRequiresWorkingProbe();
  void apvOutputHiddenWhenEncoderMissing();

private:
  QString writeFakeFfmpeg(const QString &name, const QStringList &encoders,
                          const QStringList &decoders, bool apvProbeOk);
  std::unique_ptr<FFmpegService> serviceWithFake(const QString &scriptPath);

  std::unique_ptr<QTemporaryDir> m_settingsDir;
  std::unique_ptr<QTemporaryDir> m_fakeDir;
};

void TestCapabilityFilter::initTestCase() {
#if defined(Q_OS_WIN)
  QSKIP("The fake-FFmpeg capability probe uses a POSIX shell script");
#else
  m_settingsDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_settingsDir->isValid());
  m_fakeDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_fakeDir->isValid());

  QCoreApplication::setOrganizationName(QStringLiteral("FFChanTests"));
  QCoreApplication::setApplicationName(QStringLiteral("CapabilityFilterTest"));
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
  FFChan::initializeSettings(m_settingsDir->filePath(QStringLiteral("ffchan_config.yaml")));
  FFChan::setSetting(QStringLiteral("ffmpeg/use-bundled"), QStringLiteral("false"));
#endif
}

void TestCapabilityFilter::cleanupTestCase() {
  m_fakeDir.reset();
  m_settingsDir.reset();
}

QString TestCapabilityFilter::writeFakeFfmpeg(const QString &name, const QStringList &encoders,
                                              const QStringList &decoders, bool apvProbeOk) {
  const QString path = m_fakeDir->filePath(name);
  QString script = QStringLiteral(R"SH(#!/usr/bin/env bash
set -u
case "${1:-}" in
  -version)
    echo "ffmpeg version fake-capability-test"
    exit 0
    ;;
esac
case "$*" in
  *-encoders*)
    printf 'Encoders:\n'
    printf ' V..... = Video\n'
    printf ' A..... = Audio\n'
    printf ' ------\n'
__ENCODERS__
    exit 0
    ;;
esac
case "$*" in
  *-decoders*)
    printf 'Decoders:\n'
    printf ' V..... = Video\n'
    printf ' A..... = Audio\n'
    printf ' ------\n'
__DECODERS__
    exit 0
    ;;
esac
case "$*" in
  *-hwaccels*)
    printf 'Hardware acceleration methods:\n'
    exit 0
    ;;
esac
case "$*" in
  *"-c:v apv_vulkan"*)
    exit __APV_EXIT__
    ;;
esac
exit 1
)SH");
  QString encoderBody;
  for (const QString &line : encoders) {
    encoderBody += QStringLiteral("    printf '%s\\n' \"") + line + QStringLiteral("\"\n");
  }
  QString decoderBody;
  for (const QString &line : decoders) {
    decoderBody += QStringLiteral("    printf '%s\\n' \"") + line + QStringLiteral("\"\n");
  }
  script.replace(QStringLiteral("__ENCODERS__"), encoderBody.trimmed());
  script.replace(QStringLiteral("__DECODERS__"), decoderBody.trimmed());
  script.replace(QStringLiteral("__APV_EXIT__"), apvProbeOk ? QStringLiteral("0") : QStringLiteral("1"));

  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return QString();
  file.write(script.toUtf8());
  file.close();
  QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner |
                                    QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther |
                                    QFile::ExeOther);
  return path;
}

std::unique_ptr<FFmpegService> TestCapabilityFilter::serviceWithFake(const QString &scriptPath) {
  FFChan::setSetting(QStringLiteral("ffmpeg-path"), scriptPath);
  auto service = std::make_unique<FFmpegService>();
  service->refreshVersion();
  return service;
}

void TestCapabilityFilter::missingEncodersAreHiddenEverywhere() {
  const QString fake = writeFakeFfmpeg(
      QStringLiteral("ffmpeg-no-retro.sh"),
      fakeEncoderLines({QStringLiteral("libx264"), QStringLiteral("libx265"),
                        QStringLiteral("mpeg4"), QStringLiteral("ffv1"),
                        QStringLiteral("prores_ks"), QStringLiteral("aac"),
                        QStringLiteral("libmp3lame"), QStringLiteral("pcm_s16le"),
                        QStringLiteral("pcm_u8"), QStringLiteral("adpcm_ms"),
                        QStringLiteral("wmav1"), QStringLiteral("wmav2"),
                        QStringLiteral("nellymoser")}),
      {QStringLiteral("h264"), QStringLiteral("hevc")}, true);
  QVERIFY2(!fake.isEmpty(), "failed to write the fake ffmpeg script");

  auto service = serviceWithFake(fake);
  QVERIFY2(!service->ffmpegVersion().isEmpty(), "fake ffmpeg -version was rejected");

  const QStringList aviVideo = optionIds(service->compatibleVideoCodecs(QStringLiteral("avi")));
  QVERIFY(aviVideo.contains(QStringLiteral("libx264")));
  QVERIFY(!aviVideo.contains(QStringLiteral("cinepak")));
  QVERIFY(!aviVideo.contains(QStringLiteral("msvideo1")));
  QVERIFY(!aviVideo.contains(QStringLiteral("zmbv")));

  const QStringList movVideo = optionIds(service->compatibleVideoCodecs(QStringLiteral("mov")));
  QVERIFY(!movVideo.contains(QStringLiteral("qtrle")));
  QVERIFY(!movVideo.contains(QStringLiteral("rpza")));
  QVERIFY(!movVideo.contains(QStringLiteral("svq1")));

  const QStringList wavAudio = optionIds(service->compatibleAudioCodecs(QStringLiteral("wav")));
  QVERIFY(wavAudio.contains(QStringLiteral("pcm_u8")));
  QVERIFY(wavAudio.contains(QStringLiteral("adpcm_ms")));
  QVERIFY(!wavAudio.contains(QStringLiteral("libgsm")));

  const QStringList wmvAudio = optionIds(service->compatibleAudioCodecs(QStringLiteral("wmv")));
  QVERIFY(wmvAudio.contains(QStringLiteral("wmav1")));
  QVERIFY(wmvAudio.contains(QStringLiteral("wmav2")));
}

void TestCapabilityFilter::amrContainerDisappearsWithoutEncoder() {
  const QString fake = writeFakeFfmpeg(
      QStringLiteral("ffmpeg-no-amr.sh"),
      fakeEncoderLines({QStringLiteral("libx264"), QStringLiteral("aac"),
                        QStringLiteral("libmp3lame"), QStringLiteral("pcm_s16le")}),
      {QStringLiteral("h264")}, true);
  QVERIFY2(!fake.isEmpty(), "failed to write the fake ffmpeg script");
  auto service = serviceWithFake(fake);

  const QStringList containers = service->availableContainers();
  QVERIFY2(!containers.contains(QStringLiteral("amr")),
           "AMR output container must be hidden when libopencore_amrnb is missing");
  const QStringList threeGpAudio =
      optionIds(service->compatibleAudioCodecs(QStringLiteral("3gp")));
  QVERIFY(!threeGpAudio.contains(QStringLiteral("libopencore_amrnb")));
  QVERIFY(threeGpAudio.contains(QStringLiteral("aac")));

  // A build that does compile it must keep both the option and the container.
  const QString fakeWithAmr = writeFakeFfmpeg(
      QStringLiteral("ffmpeg-with-amr.sh"),
      fakeEncoderLines({QStringLiteral("libx264"), QStringLiteral("aac"),
                        QStringLiteral("libopencore_amrnb")}),
      {QStringLiteral("h264")}, true);
  auto amrService = serviceWithFake(fakeWithAmr);
  QVERIFY(amrService->availableContainers().contains(QStringLiteral("amr")));
  QVERIFY(optionIds(amrService->compatibleAudioCodecs(QStringLiteral("3gp")))
              .contains(QStringLiteral("libopencore_amrnb")));
}

void TestCapabilityFilter::apvOutputRequiresWorkingProbe() {
  // Decoder + encoder + a *successful* apv_vulkan probe.
  const QString fakeOk = writeFakeFfmpeg(
      QStringLiteral("ffmpeg-apv-ok.sh"),
      fakeEncoderLines({QStringLiteral("libx264"), QStringLiteral("aac"),
                        QStringLiteral("apv_vulkan")}),
      {QStringLiteral("h264"), QStringLiteral("apv")}, true);
  QVERIFY2(!fakeOk.isEmpty(), "failed to write the fake ffmpeg script");
  auto okService = serviceWithFake(fakeOk);

  const QStringList containers = okService->availableContainers();
  QVERIFY2(containers.contains(QStringLiteral("apv")),
           "APV raw container must appear when apv_vulkan probes successfully");
  QVERIFY(optionIds(okService->compatibleVideoCodecs(QStringLiteral("apv")))
              .contains(QStringLiteral("apv_vulkan")));
  for (const QString &container :
       {QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("mov")}) {
    QVERIFY2(optionIds(okService->compatibleVideoCodecs(container))
                 .contains(QStringLiteral("apv_vulkan")),
             qPrintable(container));
  }

  // Same build, but the empty encode probe fails: no APV anywhere.
  const QString fakeFail = writeFakeFfmpeg(
      QStringLiteral("ffmpeg-apv-fail.sh"),
      fakeEncoderLines({QStringLiteral("libx264"), QStringLiteral("aac"),
                        QStringLiteral("apv_vulkan")}),
      {QStringLiteral("h264"), QStringLiteral("apv")}, false);
  auto failService = serviceWithFake(fakeFail);
  QVERIFY2(!failService->availableContainers().contains(QStringLiteral("apv")),
           "APV container must be hidden when the apv_vulkan probe fails");
  QVERIFY(!optionIds(failService->compatibleVideoCodecs(QStringLiteral("mkv")))
               .contains(QStringLiteral("apv_vulkan")));
}

void TestCapabilityFilter::apvOutputHiddenWhenEncoderMissing() {
  const QString fake = writeFakeFfmpeg(
      QStringLiteral("ffmpeg-no-apv.sh"),
      fakeEncoderLines({QStringLiteral("libx264"), QStringLiteral("aac")}),
      {QStringLiteral("h264"), QStringLiteral("apv")}, true);
  QVERIFY2(!fake.isEmpty(), "failed to write the fake ffmpeg script");
  auto service = serviceWithFake(fake);

  QVERIFY(!service->availableContainers().contains(QStringLiteral("apv")));
  for (const QString &container :
       {QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("mov")}) {
    QVERIFY2(!optionIds(service->compatibleVideoCodecs(container))
                  .contains(QStringLiteral("apv_vulkan")),
             qPrintable(container));
  }
}

QTEST_MAIN(TestCapabilityFilter)
#include "tst_capability_filter.moc"
