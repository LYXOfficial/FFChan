// Class lifecycle for LinuxFFmpegSetup.
//
// The implementation is split by responsibility under services/linuxsetup/;
// this translation unit only keeps the constructor/destructor.  See
// .agents/refactor/plan-core.md §5.2.
#include "services/LinuxFFmpegSetup.h"

namespace FFChan {

LinuxFFmpegSetup::LinuxFFmpegSetup(QObject *parent) : QObject(parent) {}

LinuxFFmpegSetup::~LinuxFFmpegSetup() {
  cancelInstall();
  removeInstallTempDir();
}

} // namespace FFChan
