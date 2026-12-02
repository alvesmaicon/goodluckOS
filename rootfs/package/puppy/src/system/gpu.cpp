#include "system/gpu.h"

#include "system/device.h"
#include "util.h"

MaliState maliState() {
    std::error_code ec;
    if (!fs::exists("/usr/lib/mali/mali.ko", ec)) return MaliState::Unavailable;
    if (fs::exists("/usr/lib/mali/libMali.so", ec)) return MaliState::Installed;
    if (fs::exists("/home/player/libMali.so", ec)) return MaliState::InHome;
    return MaliState::Missing;
}

bool installMali() {
    runScript("gpu-driver.sh install", true);
    return maliState() == MaliState::Installed;
}
