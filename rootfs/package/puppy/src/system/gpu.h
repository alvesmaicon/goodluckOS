#pragma once
// ARM's Mali-400 driver beside Mesa's lima (gpu-driver.sh, /usr/lib/mali): an app whose entry says GPU=mali runs on it
// when System Settings > Display & Audio prefers it (Prefs::gpuMali). Its user-space part, libMali.so, is ARM's and
// not shipped: the player copies it to HOME and System Settings installs it from there, or System Settings downloads
// the player's own copy from Bootlin's repository over the USB cable's network.

// Unavailable: no mali.ko (a console without the Mali-400). Missing: no libMali.so. InHome: libMali.so in HOME, to
// install. Installed: ready.
enum class MaliState { Unavailable, Missing, InHome, Installed };

MaliState maliState();
bool installMali();     // true once installed

enum class MaliDownload { Installed, NoDownload, WrongFile, Failed };
MaliDownload downloadMali();   // waits for the download, so from a worker thread
