// Class lifecycle for LinuxFFmpegSetup.
//
// The implementation is split by responsibility under services/linuxsetup/;
// this translation unit only keeps the constructor/destructor.  See
// .agents/refactor/plan-core.md §5.2.
#include "services/LinuxFFmpegSetup.h"

#include <QTimer>

namespace FFChan {

LinuxFFmpegSetup::LinuxFFmpegSetup(QObject *parent) : QObject(parent) {
  m_logEmitTimer = new QTimer(this);
  m_logEmitTimer->setSingleShot(true);
  m_logEmitTimer->setInterval(100);
  connect(m_logEmitTimer, &QTimer::timeout, this, [this]() {
    if (!m_logDirty)
      return;
    m_logDirty = false;
    emit installLogChanged();
  });
}

LinuxFFmpegSetup::~LinuxFFmpegSetup() {
  stopInstallProcess(true);
  removeInstallTempDir();
}

} // namespace FFChan
