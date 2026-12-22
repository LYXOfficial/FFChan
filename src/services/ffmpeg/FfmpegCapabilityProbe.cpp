#include "services/FFmpegService.h"
#include "app/Settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMetaObject>
#include <QPointer>
#include <QProcess>
#include <QStringList>
#include <QThreadPool>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dxgi.h>
#endif

namespace {

// Condenses the FFmpeg stderr of a failed hardware-encode probe into one short
// line.  Under `-v error` the first message is the root cause ("No usable
// encoding entrypoint…", "Error creating a MFX session: -9.", "DLL … failed to
// open"); everything after it is the generic "Error while opening encoder" /
// "Nothing was written into output file…" epilogue that every failed encode
// prints.  The settings card and the first-run wizard print the result verbatim
// — a missing QSV on Ivy Bridge otherwise looks like "FFmpeg was built without
// QSV" and sends users off to reinstall the wrong build.
QString summarizeProbeError(const QByteArray &stderrBytes) {
  auto shorten = [](QString text) {
    static constexpr qsizetype kMaxLen = 160;
    if (text.size() > kMaxLen)
      text = text.left(kMaxLen - 1) + QChar(0x2026);
    return text;
  };
  const QStringList lines = QString::fromLocal8Bit(stderrBytes).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
  QString firstLine;
  QString genericLine;
  for (const QString &raw : lines) {
    QString line = raw.trimmed();
    // FFmpeg prefixes every message with one or more "[module @ 0x…]" tags.
    while (line.startsWith(QLatin1Char('['))) {
      const qsizetype close = line.indexOf(QLatin1String("] "));
      if (close <= 0 || close > 80)
        break;
      line = line.mid(close + 2).trimmed();
    }
    if (line.isEmpty())
      continue;
    if (firstLine.isEmpty())
      firstLine = line;
    if (line.startsWith(QLatin1String("Error while opening encoder"))) {
      if (genericLine.isEmpty())
        genericLine = line;
      continue;
    }
    if (line.startsWith(QLatin1String("Nothing was written")))
      continue;
    return shorten(line);
  }
  if (!genericLine.isEmpty())
    return shorten(genericLine);
  return shorten(firstLine);
}

} // namespace

namespace FFChan {

QString FFmpegService::capabilityKey(const QString &path) {
  const QFileInfo fi(path);
  return path + QLatin1Char('|') + QString::number(fi.size()) + QLatin1Char('|') +
         QString::number(fi.lastModified().toMSecsSinceEpoch());
}

void FFmpegService::applyCapabilitySnapshot(const CapabilitySnapshot &snapshot) {
  bool hwChanged = false;
  auto assign = [&hwChanged](QStringList &dst, const QStringList &src) {
    if (dst != src) {
      dst = src;
      hwChanged = true;
    }
  };
  assign(m_gpuVendors, snapshot.gpuVendors);
  assign(m_availableHwApis, snapshot.availableHwApis);
  assign(m_hwEncoders, snapshot.hwEncoders);
  assign(m_hwDecoders, snapshot.hwDecoders);
  assign(m_hwUnverifiedEncoders, snapshot.hwUnverifiedEncoders);
  if (m_hwEncoderProbeErrors != snapshot.hwEncoderProbeErrors) {
    m_hwEncoderProbeErrors = snapshot.hwEncoderProbeErrors;
    hwChanged = true;
  }
  if (m_hwEncoderPixFmts != snapshot.hwEncoderPixFmts) {
    m_hwEncoderPixFmts = snapshot.hwEncoderPixFmts;
    hwChanged = true;
  }
  if (m_availableEncoders != snapshot.availableEncoders) {
    m_availableEncoders = snapshot.availableEncoders;
    hwChanged = true;
  }
  if (m_apvInputAvailable != snapshot.apvInputAvailable || m_apvOutputAvailable != snapshot.apvOutputAvailable ||
      m_subtitlesFilterAvailable != snapshot.subtitlesFilterAvailable) {
    m_apvInputAvailable = snapshot.apvInputAvailable;
    m_apvOutputAvailable = snapshot.apvOutputAvailable;
    m_subtitlesFilterAvailable = snapshot.subtitlesFilterAvailable;
    hwChanged = true;
  }
  if (m_ffmpegVersion != snapshot.version) {
    m_ffmpegVersion = snapshot.version;
    emit ffmpegVersionChanged();
  }
  if (hwChanged)
    emit hwEncodersChanged();
}

void FFmpegService::clearCapabilityCache() {
  const bool changed = !m_availableEncoders.isEmpty() || !m_hwEncoders.isEmpty() || !m_availableHwApis.isEmpty() ||
                       !m_hwDecoders.isEmpty() || !m_hwUnverifiedEncoders.isEmpty() ||
                       !m_hwEncoderProbeErrors.isEmpty() || m_apvInputAvailable || m_apvOutputAvailable ||
                       m_subtitlesFilterAvailable;
  m_availableEncoders.clear();
  m_hwEncoders.clear();
  m_availableHwApis.clear();
  m_hwDecoders.clear();
  m_hwUnverifiedEncoders.clear();
  m_hwEncoderProbeErrors.clear();
  m_hwEncoderPixFmts.clear();
  m_apvInputAvailable = false;
  m_apvOutputAvailable = false;
  m_subtitlesFilterAvailable = false;
  if (changed)
    emit hwEncodersChanged();
}

void FFmpegService::refreshVersion() {
  // Same binary as a previous probe: restore the cached capabilities instead of
  // spawning the whole probe again (the settings page re-runs this on every
  // path change, and the probe takes seconds).
  const QString probePath = ffmpegPath();
  const QString probeKey = capabilityKey(probePath);
  if (const auto it = m_capabilitySnapshots.constFind(probeKey); it != m_capabilitySnapshots.constEnd()) {
    ++m_probeGeneration;
    m_activeProbeKey.clear();
    applyCapabilitySnapshot(*it);
    return;
  }
  // Avoid stacking duplicate probes when multiple settings keys change back to
  // back (e.g. ffmpeg-path + ffmpeg/user-choice right after an install).
  if (!m_activeProbeKey.isEmpty() && m_activeProbeKey == probeKey)
    return;

  m_activeProbeKey = probeKey;
  const quint64 gen = ++m_probeGeneration;
  const QString vaDev = getSetting("ffmpeg/vaapi-device", "/dev/dri/renderD128");
  const QString effectiveVaDev = vaDev.isEmpty() ? QStringLiteral("/dev/dri/renderD128") : vaDev;
  const QPointer<FFmpegService> self(this);

  QThreadPool::globalInstance()->start([self, probePath, probeKey, effectiveVaDev, gen]() {
    CapabilitySnapshot snapshot;
    QProcess proc;
    proc.start(probePath, QStringList() << QStringLiteral("-version"));
    if (!proc.waitForFinished(1500) || proc.exitCode() != 0) {
      if (!self)
        return;
      QMetaObject::invokeMethod(
          self,
          [self, probeKey, gen]() {
            if (!self || gen != self->m_probeGeneration)
              return;
            self->m_activeProbeKey.clear();
            // A failed `-version` means every cached capability belongs to the
            // old binary (or to a build that no longer exists): never keep
            // advertising encoders/hardware the current FFmpeg cannot run.
            if (!self->m_ffmpegVersion.isEmpty()) {
              self->m_ffmpegVersion.clear();
              emit self->ffmpegVersionChanged();
            }
            self->clearCapabilityCache();
            self->m_capabilitySnapshots.remove(probeKey);
          },
          Qt::QueuedConnection);
      return;
    }

    snapshot.version = QString::fromUtf8(proc.readAllStandardOutput()).section('\n', 0, 0).trimmed();

    // 1. Detect ACTUAL GPU vendors on this machine (so AMD users never see CUDA/NVENC!)
    QStringList vendors;
#if defined(Q_OS_MAC)
    vendors << QStringLiteral("Apple");
#elif defined(Q_OS_WIN)
    {
      // Native Windows DXGI enumeration (<1ms, zero subprocesses, skips software renderer!)
      IDXGIFactory1 *factory = nullptr;
      if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory))) && factory) {
        IDXGIAdapter1 *adapter = nullptr;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
          DXGI_ADAPTER_DESC1 desc{};
          if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            if (desc.VendorId == 0x1002 && !vendors.contains(QStringLiteral("AMD")))
              vendors << QStringLiteral("AMD");
            else if (desc.VendorId == 0x10DE && !vendors.contains(QStringLiteral("NVIDIA")))
              vendors << QStringLiteral("NVIDIA");
            else if (desc.VendorId == 0x8086 && !vendors.contains(QStringLiteral("Intel")))
              vendors << QStringLiteral("Intel");
            else if ((desc.VendorId == 0x5143 || desc.VendorId == 0x4D4F4351) &&
                     !vendors.contains(QStringLiteral("Qualcomm")))
              vendors << QStringLiteral("Qualcomm");
          }
          adapter->Release();
        }
        factory->Release();
      }
    }
#else
    {
      QDir drmDir(QStringLiteral("/sys/class/drm"));
      const QStringList cards =
          drmDir.entryList(QStringList() << QStringLiteral("card*"), QDir::Dirs | QDir::NoDotAndDotDot);
      for (const QString &card : cards) {
        if (card.contains('-'))
          continue; // skip connector entries like card1-DP-1
        QFile vf(drmDir.filePath(card + QStringLiteral("/device/vendor")));
        if (vf.open(QIODevice::ReadOnly)) {
          const QString hex = QString::fromUtf8(vf.readAll()).trimmed().toLower();
          if (hex == QStringLiteral("0x1002") && !vendors.contains(QStringLiteral("AMD")))
            vendors << QStringLiteral("AMD");
          else if (hex == QStringLiteral("0x10de") && !vendors.contains(QStringLiteral("NVIDIA")))
            vendors << QStringLiteral("NVIDIA");
          else if (hex == QStringLiteral("0x8086") && !vendors.contains(QStringLiteral("Intel")))
            vendors << QStringLiteral("Intel");
          else if (hex == QStringLiteral("0x5143") && !vendors.contains(QStringLiteral("Qualcomm")))
            vendors << QStringLiteral("Qualcomm");
        }
      }
    }
#endif
    snapshot.gpuVendors = vendors;

    // 2. Query FFmpeg compiled hwaccels and encoders
    QString hwaccelsOut;
    {
      QProcess hwProc;
      hwProc.start(probePath, QStringList() << QStringLiteral("-hide_banner") << QStringLiteral("-hwaccels"));
      if (hwProc.waitForFinished(1500) && hwProc.exitCode() == 0) {
        hwaccelsOut = QString::fromUtf8(hwProc.readAllStandardOutput());
      }
    }
    QString encodersOut;
    {
      QProcess encProc;
      encProc.start(probePath, QStringList() << QStringLiteral("-hide_banner") << QStringLiteral("-encoders"));
      if (encProc.waitForFinished(2500) && encProc.exitCode() == 0) {
        encodersOut = QString::fromUtf8(encProc.readAllStandardOutput());
      }
    }

    const bool hasAmd = vendors.contains(QStringLiteral("AMD"));
    const bool hasNvidia = vendors.contains(QStringLiteral("NVIDIA"));
    const bool hasIntel = vendors.contains(QStringLiteral("Intel"));
    const bool unknownGpu = vendors.isEmpty();

    // Candidate -> FFmpeg's own explanation of the failed probe (empty for
    // candidates this build does not ship at all).
    QHash<QString, QString> probeErrors;
    auto probeEncoder = [&](const QString &enc, const QString &pixFmtOverride = QString()) -> bool {
      if (!encodersOut.contains(QStringLiteral(" ") + enc + QStringLiteral(" ")))
        return false;
      QStringList args;
      args << QStringLiteral("-hide_banner") << QStringLiteral("-v") << QStringLiteral("error");
      if (enc.endsWith(QStringLiteral("_vaapi"))) {
        if (!QFileInfo::exists(effectiveVaDev))
          return false;
        args << QStringLiteral("-vaapi_device") << effectiveVaDev << QStringLiteral("-f") << QStringLiteral("lavfi")
             << QStringLiteral("-i") << QStringLiteral("color=black:s=256x256:d=0.05") << QStringLiteral("-vf")
             << QStringLiteral("format=nv12,hwupload");
      } else {
        args << QStringLiteral("-f") << QStringLiteral("lavfi") << QStringLiteral("-i")
             << QStringLiteral("color=black:s=256x256:d=0.05");
        const QString probePixFmt =
            pixFmtOverride.isEmpty() &&
                    (enc.endsWith(QStringLiteral("_amf")) || enc.endsWith(QStringLiteral("_qsv")) ||
                     enc.endsWith(QStringLiteral("_nvenc")))
                ? QStringLiteral("nv12")
                : pixFmtOverride;
        if (!probePixFmt.isEmpty())
          args << QStringLiteral("-pix_fmt") << probePixFmt;
      }
      args << QStringLiteral("-c:v") << enc;
      if (enc.endsWith(QStringLiteral("_mf"))) {
        // MediaFoundation silently falls back to its software MFT; only the
        // hardware encoder MFT (Intel/AMD driver) is worth advertising, so the
        // probe must reject the software path outright.
        args << QStringLiteral("-hw_encoding") << QStringLiteral("1");
      }
      args << QStringLiteral("-f") << QStringLiteral("null") << QStringLiteral("-");
      QProcess p;
      p.start(probePath, args);
      if (p.waitForFinished(2500) && p.exitCode() == 0)
        return true;
      if (p.state() != QProcess::NotRunning) {
        p.kill();
        p.waitForFinished(500);
      }
      QString reason = summarizeProbeError(p.readAllStandardError());
      if (reason.isEmpty())
        reason = QStringLiteral("probe timed out or produced no output");
      if (!probeErrors.contains(enc))
        probeErrors.insert(enc, reason);
      return false;
    };

    // MediaFoundation MFTs differ per driver: some only take NV12, others take
    // yuv420p (and a 10-bit HEVC MFT may want P010).  Probe the formats in order
    // and remember the one that worked so the encode path feeds exactly that.
    auto probeMfEncoder = [&](const QString &enc) -> bool {
      QStringList formats{QStringLiteral("nv12"), QStringLiteral("yuv420p")};
      if (enc.startsWith(QStringLiteral("hevc_")))
        formats << QStringLiteral("p010le");
      for (const QString &fmt : formats) {
        if (probeEncoder(enc, fmt)) {
          snapshot.hwEncoderPixFmts.insert(enc, fmt);
          return true;
        }
      }
      snapshot.hwEncoderPixFmts.remove(enc);
      return false;
    };

    QStringList candidates;
    QStringList apis;
#if defined(Q_OS_MAC)
    Q_UNUSED(hasAmd);
    Q_UNUSED(hasNvidia);
    Q_UNUSED(hasIntel);
    Q_UNUSED(unknownGpu);
    apis << QStringLiteral("videotoolbox");
    candidates << QStringLiteral("h264_videotoolbox") << QStringLiteral("hevc_videotoolbox");
#elif defined(Q_OS_WIN)
    if (hasAmd || unknownGpu) {
      candidates << QStringLiteral("h264_amf") << QStringLiteral("hevc_amf") << QStringLiteral("av1_amf");
    }
    if (hasNvidia || unknownGpu) {
      candidates << QStringLiteral("h264_nvenc") << QStringLiteral("hevc_nvenc") << QStringLiteral("av1_nvenc");
    }
    if (hasIntel || unknownGpu) {
      candidates << QStringLiteral("h264_qsv") << QStringLiteral("hevc_qsv") << QStringLiteral("av1_qsv")
                 << QStringLiteral("vp9_qsv");
    }
    // MediaFoundation: Windows-only, vendor-agnostic, and the last hardware
    // encode path left for Intel iGPUs too old for oneVPL (Gen7 / HD 4000 and
    // earlier).  Probed after the vendor encoders so the list order stays
    // NVENC/AMF/QSV first.
    candidates << QStringLiteral("h264_mf") << QStringLiteral("hevc_mf") << QStringLiteral("av1_mf");
#else
    if ((hasAmd || hasIntel || unknownGpu) && hwaccelsOut.contains(QStringLiteral("vaapi")) &&
        QFileInfo::exists(effectiveVaDev)) {
      apis << QStringLiteral("vaapi");
      candidates << QStringLiteral("h264_vaapi") << QStringLiteral("hevc_vaapi") << QStringLiteral("av1_vaapi")
                 << QStringLiteral("vp9_vaapi");
    }
    // `unknownGpu` must still probe these: /sys/class/drm is empty on some
    // Optimus / proprietary-driver setups, and the 2.5 s encode below is what
    // decides anyway — hiding them made working NVENC/QSV/AMF missing from the UI.
    if ((hasAmd || unknownGpu) && hwaccelsOut.contains(QStringLiteral("amf"))) {
      candidates << QStringLiteral("h264_amf") << QStringLiteral("hevc_amf") << QStringLiteral("av1_amf");
    }
    if ((hasNvidia || unknownGpu) && hwaccelsOut.contains(QStringLiteral("cuda"))) {
      apis << QStringLiteral("cuda");
      candidates << QStringLiteral("h264_nvenc") << QStringLiteral("hevc_nvenc") << QStringLiteral("av1_nvenc");
    }
    if ((hasIntel || unknownGpu) && hwaccelsOut.contains(QStringLiteral("qsv"))) {
      apis << QStringLiteral("qsv");
      candidates << QStringLiteral("h264_qsv") << QStringLiteral("hevc_qsv") << QStringLiteral("av1_qsv")
                 << QStringLiteral("vp9_qsv");
    }
    // NOTE: Vulkan Video is decode-only in practice; there is no verified
    // Vulkan encoder here. Exposing it in the hardware-encode API list made the
    // UI claim hardware encoding while silently falling back to CPU.
#endif

    QStringList detected;
    for (const QString &enc : candidates) {
      const bool ok = enc.endsWith(QStringLiteral("_mf")) ? probeMfEncoder(enc) : probeEncoder(enc);
      if (ok)
        detected << enc;
    }

    // Expose ONLY APIs verified to have working hardware encoders (or D3D11VA decode on Windows)
    auto hasSuffix = [&](const QString &suf) {
      for (const QString &e : detected)
        if (e.endsWith(suf))
          return true;
      return false;
    };
#if defined(Q_OS_WIN)
    if (hasSuffix(QStringLiteral("_amf")))
      apis << QStringLiteral("amf");
    if (hasSuffix(QStringLiteral("_nvenc")))
      apis << QStringLiteral("cuda");
    if (hasSuffix(QStringLiteral("_qsv")))
      apis << QStringLiteral("qsv");
    if (hasSuffix(QStringLiteral("_mf")))
      apis << QStringLiteral("mf");
    if (hwaccelsOut.contains(QStringLiteral("d3d11va")))
      apis << QStringLiteral("d3d11va");
#else
    if (hasSuffix(QStringLiteral("_amf")) && !apis.contains(QStringLiteral("amf"))) {
      apis << QStringLiteral("amf");
    }
#endif

    // Cache the complete encoder list so the UI never advertises an encoder the
    // local FFmpeg build did not compile in (e.g. Ubuntu omits libopencore_amrnb).
    for (const QString &line : encodersOut.split(QLatin1Char('\n'))) {
      const QStringList parts = line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
      if (parts.size() < 2 || parts.first().size() != 6)
        continue;
      const QChar kind = parts.first().at(0);
      if (kind != QLatin1Char('V') && kind != QLatin1Char('A') && kind != QLatin1Char('S'))
        continue;
      snapshot.availableEncoders.insert(parts.at(1));
    }

    // APV is capability-gated: hide import/export unless the local FFmpeg has
    // the APV decoder / a working APV encoder (currently apv_vulkan only).
    QString decodersOut;
    {
      QProcess decProc;
      decProc.start(probePath, QStringList() << QStringLiteral("-hide_banner") << QStringLiteral("-decoders"));
      if (decProc.waitForFinished(2500) && decProc.exitCode() == 0) {
        decodersOut = QString::fromUtf8(decProc.readAllStandardOutput());
      }
    }
    for (const QString &line : decodersOut.split(QLatin1Char('\n'))) {
      const QStringList parts = line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
      if (parts.size() >= 2 && parts.first().size() == 6 &&
          (parts.first().at(0) == QLatin1Char('V') || parts.first().at(0) == QLatin1Char('A') ||
           parts.first().at(0) == QLatin1Char('S')) &&
          parts.at(1) == QStringLiteral("apv")) {
        snapshot.apvInputAvailable = true;
        break;
      }
    }

    if (snapshot.availableEncoders.contains(QStringLiteral("apv_vulkan"))) {
      QProcess apvProc;
      apvProc.start(probePath, QStringList()
                                   << QStringLiteral("-hide_banner") << QStringLiteral("-v") << QStringLiteral("error")
                                   << QStringLiteral("-init_hw_device") << QStringLiteral("vulkan")
                                   << QStringLiteral("-f") << QStringLiteral("lavfi") << QStringLiteral("-i")
                                   << QStringLiteral("color=black:s=64x64:d=0.05")
                                   // APV only accepts 4:2:2 10-bit; uploading nv12
                                   // fails with "Unsupported sw_format nv12 for APV".
                                   << QStringLiteral("-vf") << QStringLiteral("format=yuv422p10le,hwupload")
                                   << QStringLiteral("-c:v") << QStringLiteral("apv_vulkan") << QStringLiteral("-f")
                                   << QStringLiteral("null") << QStringLiteral("-"));
      snapshot.apvOutputAvailable = apvProc.waitForFinished(5000) && apvProc.exitCode() == 0;
    }

    // Burn-in subtitles need the libass-backed `subtitles` filter.  Distro
    // builds without --enable-libass reject the whole graph at encode time, so
    // probe it up-front and let the UI hide the burn mode (soft subs remain).
    {
      QProcess filtersProc;
      filtersProc.start(probePath, QStringList() << QStringLiteral("-hide_banner") << QStringLiteral("-filters"));
      if (filtersProc.waitForFinished(2500) && filtersProc.exitCode() == 0) {
        const QStringList lines = QString::fromUtf8(filtersProc.readAllStandardOutput()).split(QLatin1Char('\n'));
        for (const QString &line : lines) {
          const QStringList parts = line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
          if (parts.size() >= 2 && parts.at(1) == QStringLiteral("subtitles")) {
            snapshot.subtitlesFilterAvailable = true;
            break;
          }
        }
      }
    }

    // Compiled hardware decoders: no per-codec probe (that would need a real
    // stream per codec); the UI only claims they exist, the playback API picker
    // stays the single source of truth for "hardware decode is active".
    QStringList hwDecoders;
    static const QStringList hwSuffixes = {
        QStringLiteral("_cuvid"),   QStringLiteral("_qsv"),     QStringLiteral("_vaapi"),
        QStringLiteral("_d3d11va"), QStringLiteral("_dxva2"),   QStringLiteral("_videotoolbox"),
        QStringLiteral("_vulkan"),  QStringLiteral("_v4l2m2m"), QStringLiteral("_mediacodec")};
    for (const QString &line : decodersOut.split(QLatin1Char('\n'))) {
      const QStringList parts = line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
      if (parts.size() < 2)
        continue;
      const QString &name = parts.at(1);
      for (const QString &suf : hwSuffixes) {
        if (name.endsWith(suf)) {
          hwDecoders << name;
          break;
        }
      }
    }
    hwDecoders.removeDuplicates();

    // Encoders FFmpeg was built with but the real encode probe rejected: show them
    // muted so a missing entry is explained instead of silently absent.
    QStringList unverified;
    for (const QString &enc : candidates) {
      if (!detected.contains(enc) && encodersOut.contains(QStringLiteral(" ") + enc + QStringLiteral(" ")))
        unverified << enc;
    }
    unverified.removeDuplicates();

    QStringList probeErrorLines;
    for (const QString &enc : unverified) {
      const QString reason = probeErrors.value(enc);
      probeErrorLines << (reason.isEmpty() ? enc : enc + QStringLiteral(" · ") + reason);
    }

    snapshot.availableHwApis = apis;
    snapshot.hwEncoders = detected;
    snapshot.hwDecoders = hwDecoders;
    snapshot.hwUnverifiedEncoders = unverified;
    snapshot.hwEncoderProbeErrors = probeErrorLines.join(QLatin1Char('\n'));

    if (!self)
      return;
    QMetaObject::invokeMethod(
        self,
        [self, probeKey, snapshot, gen]() {
          if (!self || gen != self->m_probeGeneration)
            return;
          self->m_activeProbeKey.clear();
          self->m_capabilitySnapshots.insert(probeKey, snapshot);
          self->applyCapabilitySnapshot(snapshot);
        },
        Qt::QueuedConnection);
  });
}

} // namespace FFChan
