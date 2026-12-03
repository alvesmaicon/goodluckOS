#include "system/gpu.h"

#include "system/device.h"

#include <sys/wait.h>
#include "util.h"

MaliState maliState() {
    std::error_code ec;
    if (!fs::exists("/usr/lib/mali/mali.ko", ec)) return MaliState::Unavailable;
    if (fs::exists("/usr/lib/mali/libMali.so", ec)) return MaliState::Installed;
    if (fs::exists("/home/player/libMali.so", ec)) return MaliState::InHome;
    return MaliState::Missing;
}

MaliDownload downloadMali() {
    const int rc = std::system("doas /usr/local/bin/gpu-driver.sh download >/dev/null 2>&1");
    if (maliState() == MaliState::Installed) return MaliDownload::Installed;
    const int code = WIFEXITED(rc) ? WEXITSTATUS(rc) : -1;
    return code == 3 ? MaliDownload::NoDownload : code == 4 ? MaliDownload::WrongFile : MaliDownload::Failed;
}

bool installMali() {
    runScript("gpu-driver.sh install", true);
    return maliState() == MaliState::Installed;
}
