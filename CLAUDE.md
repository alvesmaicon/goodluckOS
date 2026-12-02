# goodluckOS fork: notes for Claude

This is **alvesmaicon/goodluckOS**, a personal fork of **CodeZombie/goodluckOS** (author: Jeremy). It adds features and fixes for one console, a **GA36-MB v1.1 (Allwinner A33)** R36S clone. Fixes go upstream as small PRs; the rest stays here. Discussion [#3](https://github.com/alvesmaicon/goodluckOS/discussions/3) lists what is ahead of upstream and the state of each change. It is edited on GitHub, not in the repo.

## Building: never the full image for a small change

A full image takes 1-2 hours and is only needed for a new card. Use `dev/gl` (see `dev/README.md`):

- Puppy, the launcher with System Settings in it (`rootfs/package/puppy/src/`): `dev/gl app puppy`, a few seconds.
- Overlay files (`rootfs/board/my-device/rootfs-overlay/...`): no build, just `dev/gl deploy <paths>`.
- Mesa patch: `dev/gl rootfs mesa3d-rebuild`, then copy `libgallium-*.so`.
- Kernel/DTS: `dev/gl kernel`, then write `android_boot_a33.img` at sector 172032. It also builds ARM's Mali module, `dev/out/mali.ko`, which the rootfs keeps at `/usr/lib/mali/mali.ko` (`dev/gl ext4` puts it there, `dev/gl deploy usr/lib/mali/mali.ko` sends it).
- Luanti is not in this repository: it is an app from the engine's fork (`../luanti-518`, alvesmaicon/luanti, branch `handheld/5.18`, a task on a short-lived branch there), whose `goodluckos/` holds the mods and the app's files. `goodluckos/dev.sh` there builds the zip with this repository's Buildroot (the `goodluck-work` volume); `dev/app-console.sh send <card> <zip>` puts it in `HOME/apps`, then System Settings -> System -> App Installer on the console.
- The scraper is an app too, from its own repository (`../goodluckOS-scraper`, alvesmaicon/goodluckOS-scraper): gl-scrape, its ImGui screen and its tests. `./build.sh` there builds the zip in its own container, with ScreenScraper's developer credentials from that repository's `.env` or CI secrets, never from git.
- UI check without the console: `dev/gl shot puppy <name> "<keys> |"`, then look at the PNG.
- Regression check: `dev/gl scenes <dir>` before and after a change, then `dev/gl scenes-diff <dir> <dir>` (pixel for pixel, `dev/scenes/scenes.txt`); `dev/gl scenes <dir> <name>...` runs only those. Its games are fake; README screenshots need the real covers (the owner's `readme-shots.sh` set), except System Settings pages. `GL_FAKE_MALI=in-home|installed` shows the GPU driver rows' other states.

On the Mac, `dev/gl` runs everything in a native arm64 Debian container (Colima). The upstream `rootfs/start.sh` and `image/build.sh` are not for daily work: the compose file bind-mounts `out/` onto the case-insensitive macOS disk, and `image/Dockerfile` installs `linux-image-amd64` and `qemu-system-x86`, so it only runs on x86 or under slow emulation.

## Workflow rules (from the owner)

- Commit before every deploy to the console. Put the commit and the send in separate steps, and say what is going out and how long it takes. A serial send shows no progress and looks frozen.
- Code comments: few and one line, like Jeremy's code. The reasoning goes in the commit body.
- Any UI change (System Settings, launcher): in the same commit, update the settings tree in `README.md`, retake the affected screenshots in `docs/screenshots/` (interface in English), and add every new `tr("...")` string to `usr/share/goodluck/lang/pt-BR.lang`.
- When something user-visible changes or a PR changes state, give the owner the lines to update in discussion #3 (no commit for it).
- Never bump versions or edit upstream's `CHANGELOG.md`: Jeremy does that.
- Commits that touch a fork issue cite it as `alvesmaicon/goodluckOS#N`, so a cherry-pick upstream doesn't link to the wrong issue.
- A fork-only commit message (CLAUDE.md, `dev/`, merges of upstream) never writes an upstream number as `#N`: GitHub resolves it to CodeZombie and puts the commit on that issue's timeline, where nobody can remove it. Write `upstream PR 70`. Only commits meant for an upstream PR cite upstream issues.
- Upstream PRs: open an issue first, keep each PR small and on a branch from `origin/main` (cherry-picked from `develop`), test the PR's own image on the device. The Co-Authored-By lines in the commits already say that AI was used; the PR text doesn't repeat it. The owner reviews every diff before it goes out.
- Upstream issue or PR comments never link this fork: say the feature is ready and tested on the owner's console, and offer a PR. The owner doesn't want to pull users away from upstream.
- The owner writes in Brazilian Portuguese. Repository text (code, commits, README, PRs) is in English.

## SD cards: be careful

The owner's daily card carries `HOME/.card-name` = `extreme-daily`. Never write an image or a rootfs to it unless the owner explicitly asks for that card. Before any raw write, identify the card: read `.card-name` on the PC, or `cat /sys/block/mmcblk0/device/{name,serial}` on the console. `dev/sdcard-mac.sh` refuses that card unless you pass `--daily-card`.

Card layout (A33):

| Region | Contents |
| --- | --- |
| Sectors `[1, 172032)` | Stock boot0/u-boot/script.bin |
| Stock FAT, 36-68 MB | Contains `bootlogo.bmp`. Not in the MBR, so it is invisible |
| Sector 172032 | `android_boot_a33.img` (zImage + DTB) |
| Partition 1, 128-512 MiB | ext4 `linux` rootfs, mounted rw |
| Partition 2, 512 MiB to the end | FAT `HOME` = `/home/player` (ROMs, configs, saves, `logs/`) |

## Branches and remotes

- `origin` is upstream CodeZombie; `fork` is alvesmaicon. `develop` is the fork's main branch: start new work from it on `feat/*`, `fix/*` or `debug/*`, then merge back. `pr/*` branches start from `origin/main`.
- A branch merged into `develop` is deleted in the same step: `git worktree remove` its worktree, `git branch -d` it, and `git push fork --delete` it if it is on the fork. A `pr/*` branch goes the same way once upstream merges or closes its PR. The commits stay in `develop`, and the merge commit keeps the branch's name. Before removing a worktree, check `git status` there: uncommitted work gets committed or the owner decides.
- Upstream PRs merged: #48 (Jeferson's A/B fix), #52 (MTP HOME), #55 (boot: appctl path, no power-manager respawn), #56 (headphones + FN+DOWN), #59 (TF-2 slot), #60 (idempotent `post-build.sh`), #64 (D-pad hold-to-repeat), #66 (TF-2 card over MTP), #70 (A23 audio), #77 (MTP cancel/rename), #88 (autolaunch at boot). #69 (A23 TF-2 power) was closed: upstream's DTS split already gives both SoCs the supply.
- Upstream PRs open: #89 (charging screen when plugged in while off), #109 (CI: kernel and rootfs workflows, issue #108; branch `pr/ci`, also the fork's `main` on top of upstream's), #119 (battery percentage to 100% at the end of a charge, kernel patches 0006-0009, issue #114; `pr/battery-gauge`), #122 (battery care, issue #121; `pr/battery-care`), #124 (draft: the overlay for issue #24, a leaner Mesa patch than the fork's, two checkboxes in Jeremy's System Settings; `pr/overlay`, test image from `test/overlay-image`). The low battery warning goes upstream after #122 and #124. The learned battery resistance (patch 0010 and battery care's learning) waits for #122, since it changes the same script.
- Audio patches 0011-0018 are in `develop`. `pr/audio-v2` (from `origin/main`) has 0011-0016 and the 10 s hold in S40alsa for issue 92, not opened yet. The jack detection (0017-0018) goes upstream after a discussion with Jeremy. `sun8i-codec-analog` (0013-0018) serves the A23 too, but only `ga36mb-a33.dtsi` gives the codec the jack's interrupt; `sun8i-codec` (0012) is A33 only.
- Upstream issues that the fork's code already answers: #92/#7/#31 (audio pops, `pr/audio-v2`), #23 (Gallium HUD options, in `develop`), #24 (Mesa overlay), #5 (System Settings), #13/#14 (LED, partly). #46 is the owner's "features from my fork" list. #135 proposed USB networking and the on-device scraper: the networking is merged (#120, #180), and Jeremy took the scraper as a standalone app for the App Installer (#103), which will write into his `app-cache` (apps.sqlite) once that lands.
- `feat/vitrine` holds Jeferson's Vitrine launcher (upstream PR #51), with him as author, plus cc6c44b so it still merges into `origin/main`. It starts from upstream, not `develop`, and is the source for Puppy's Showcase style (Vitrine in pt-BR; Retro is the other one), not a branch to merge. Code taken from it keeps Jeferson as author (cherry-pick, or `Co-authored-by: Jeferson Lopes <jefersonftlopes@gmail.com>`), gets a line in Credits, and keeps the OFL files of its fonts.
- Fork issues: #1 screen artifacts (bottom repeats the top; neither the temperature nor the flex explains it, see Hardware facts); #2 Wi-Fi dongle on OTG (the board has no OTG boost, the stock firmware gives no 5 V either; host mode worked on a powered hub once the PHY took VBUS as present, a test branch since dropped; Wi-Fi drivers missing); #4 launcher music; #5 headphones reset to volume 0 (fixed in `develop` by patch 0013, close after the PR); #8 power cuts under load on battery (gauge, battery care, low battery warning, clean power off at empty by voltage or at 2 %, Voff 3.0 V, and on the RK817 the capacity learned at each empty, in `develop`; the A33 learns no capacity until its OCV curve is in the AXP; next: a full discharge test, then the upstream PR).

## Hardware facts

- The CPU is an A33 (4x Cortex-A7, armv7 hard-float), with a Mali-400 GPU (lima, GLES2 only, GLES1 for some ports) and 512 MB of RAM. Mainline Linux 7.2.
- Display: MIPI DSI JD9366 panel, 640x480 (`kernel/drivers/jd9366-ga36mbv1-2.c`). On the A33, card1 is the panel and card0 is lima.
- GPU drivers: Mesa's lima by default; ARM's closed Mali driver for apps and ports (System Settings > Display & Audio > GPU driver: ARM (Mali)), 45-70 % faster in Luanti and the Zelda ports, slower in CPU-bound Stardew. Kernel part: `kernel/mali` (ARM's GPL r6p2 driver as Péter Nyakas ported it, upstream issue 154), a module that can't sit beside lima. User part: `libMali.so` r6p2 fbdev armhf from Bootlin's mali-blobs, which its EULA forbids sharing or altering: the player copies it to HOME, `gpu-driver.sh install` copies it unchanged to `/usr/lib/mali` with libEGL/libGLESv2 links. appd (`appctl launch-application CMD 0 mali`) waits for lima's runtime suspend, unbinds it, loads mali.ko and starts the app with `LD_LIBRARY_PATH=/usr/lib/mali` and `GLIBC_TUNABLES=glibc.rtld.execstack=2` (libMali asks for an executable stack); lima comes back before the launcher. HOME's apps run on Mali unless `GPU=lima`; the system's entries and `[ARCHIVE]` ROM systems stay on lima unless `GPU=mali` (RetroArch and mpv draw through KMS, which libMali lacks); L2 + R2 keeps a game on Mesa (`gpu_mesa=` in Puppy's settings). SDL2 has a "mali" video driver (`patches/sdl2`) that starts only while `/dev/mali` exists. Mali draws into fb0, so the kernel makes it double-height and reports its address (`CONFIG_DRM_FBDEV_OVERALLOC=200`, `drm_leak_fbdev_smem=1`, needs `CONFIG_EXPERT`), with a 32 MB CMA pool. No Gallium HUD on Mali.
- DTS: `ga36mb.dtsi` (common) + `ga36mb-<soc>.dtsi` + `panel-<n>.dtsi`, one `ga36mb-<soc>-panel<n>.dts` each. The owner's console is panel 1 (`dev/gl kernel` builds it; `GL_PANEL=2` for the other).
- PMIC: AXP223 over RSB. Battery: `/sys/class/power_supply/axp20x-battery`. Its internal temperature is an IIO device with no `name` file, so find it by its path (`*axp*`). The SoC temperature is `thermal_zone0`. Trip points: passive at 75 °C, hot at 90 °C, critical at 110 °C.
- Audio: ALSA card `GA36mbAudio`, used as `hw:GA36mbAudio`. Headphones need the HPCOM route, and the speaker has a manual Speaker Switch, set by `audio-output.sh` (FN+DOWN, and triggerhappy on the jack). The A33 detects the jack (0017-0018): the codec's HMIC block reads HBIAS, which the jack's normally closed contact grounds (ADC 10 with it empty, 0 with a plug in), interrupt GIC SPI 46; the kernel reports `SW_HEADPHONE_INSERT` and a jack control, and Puppy's top bar follows it (`system/jack.cpp`). FN+DOWN overrides it until the next plug. 0013 keeps HPCOM and its protection powered, as the vendor driver does (cycling HPCOM pops). The headphone amplifier follows the streams: a supply that powers it before the DACs (0016, no thump) and waits 700 ms, muted 50 ms while the DACs power up (0014), down at reboot and power off (0015). S40alsa holds the path 10 s after a sound (`pmdown_time`). Plugging and pulling headphones in silence is quiet; each amplifier cycle with headphones in leaves a faint tic.
- USB-C data port: a configfs gadget with ACM serial (`ttyGS0`, root/root) and, by mode, MTP (umtprd, HOME plus the TF-2 card; `files`, the default) or a CDC NCM network adapter with udhcpc on `usb0` (`network`). `usb-mode.sh get|files|network` switches, the choice lives in `/etc/player-flags/usb-mode`. The A33's MUSB has 5 endpoints each way and the three functions would need 6 IN, so never put MTP and NCM in the same gadget (the bind fails with ENODEV). USB id 1d6b:0104. Without VBUS, `S30usb-gadget` falls back to serial only and won't recover by itself (`usb-mode.sh files` rebuilds it). Its stop/start can hang the gadget or the reboot; closing umtprd unbinds the gadget by itself (FunctionFS). An Android phone shares its internet with Ethernet tethering (Android 11+), the console on the phone's OTG adapter with an A-to-C cable; the phone turns the tethering off whenever the adapter goes away, a mode switch included. A Mac names a new network adapter only while its screen is unlocked (`echo 'show Plugin:InterfaceNamer' | scutil` lists it under `_Locked_` until then).
- The OTG port supplies no 5 V.
- POWER: in the launcher it opens the power menu; inside an app it only turns the screen off (`toggle-screen.sh`). The RESET button is a hardware reset.
- The bottom of the screen repeating the top of the frame (fork issue #1) is in the hardware, but not the flex: it survives a reboot, shows in the u-boot logo and fades by itself in about 30 minutes, on or off. Reseating the flex only gave it time to fade, and the panel init matches a stock v1.1 dump. Don't chase it in software.

## Known traps

- Buildroot doesn't rebuild local packages on its own: use `<pkg>-rebuild` (or `-dirclean`). `mesa3d-rebuild` doesn't reapply the patch.
- Puppy compiles as C++17 (`puppy.mk`), and `dev/gl app` the same way. Its code: `src/` has the screens (`app` runs a stack of them: launcher, keyboard, dialogs, System Settings, the button tester) and `src/system/` the device and its files, one owner each (mixer, prefs file, HUD file, clock, storage...). Settings code goes through `src/system/`, never straight to a file or a sysfs node.
- `<pkg>-rebuild` doesn't delete a file removed from a local package's source: after deleting or moving sources, run `puppy-dirclean puppy`.
- Colima's disk has 60 GB and the Mac has no room to grow it. `dev/gl slim` empties the build directories of Buildroot packages we never rebuild by hand (stamps kept, ~15 GB): `<pkg>-rebuild` on one of those fails, so use `<pkg>-dirclean <pkg>`.
- What Puppy starts in the background dies with it when appd starts an app (cgroup kill): anything that must finish (saving the mixer, a reboot request) runs in the foreground (`runScript(..., true)`).
- `post-build.sh` must stay re-runnable (upstream #60).
- HOME's "Volume was not properly unmounted" on every boot is an old power cut, not the last shutdown: Linux never clears a FAT dirty flag it found at mount, only `fsck.fat -a` does (with HOME unmounted).
- Never leave backups (`*.orig`, `*.bak`) in `/etc/init.d`: rcS/rcK run every `S??*` file there.
- A new rootfs on a card with an older HOME: appd needs `HOME/.local/launcher.sh` (contains `/usr/bin/puppy`). Without it the console hangs at "Starting system...".
- Serial: ~40 KB/s (a 6 MB kernel in ~2.5 min); `glserial.py send` prints a line every 10 % with the time left. Run long sends under Monitor so the owner sees them move. A running binary can't be overwritten ("Text file busy"): send to `/tmp` and `mv`. After a cable reconnect the console sits at a login prompt (`dev/glserial.py` logs in). The console has no `pkill`/`pgrep`. `/tmp` and `/var/log` are lost on reboot (the blackbox in `/var/lib/blackbox` keeps the kernel log).
- Git Bash on Windows rewrites `/tmp/...` arguments into Windows paths: set `MSYS_NO_PATHCONV=1`.
- MTP is ~10 MB/s; the card reader is 40-80 MB/s. Use the reader for big copies (ROMs).
- `/bin/sh` is a copy of busybox without the setuid bit (`post-build.sh`): the setuid busybox makes glibc drop `LD_*` and `GLIBC_TUNABLES`, which every `sh script` of an app needs on Mali. Any other setuid busybox applet (`env`, `su`) still drops them. An app script that sets `LD_LIBRARY_PATH` instead of adding to it (Stardew's) can't run on Mali.
- Unbinding lima with a buffer still holding its fences panicked the kernel ("kmem_cache_free from rcu_core"): kernel patch 0019 keeps lima's fence slab for the driver's life.
- The overlay over games is the Gallium HUD patched in Mesa (`rootfs/board/my-device/patches/mesa3d`): a feedback panel (`/dev/shm/hud-osd`) and a status bar (`GALLIUM_HUD_STATUS`, set by `etc/profile.d/gallium_hud.sh`). FN+UP sends signal 34 to the running app.
- Autolaunch: `appctl` starts `HOME/autolaunch` once per boot (the first line not starting with `#`); Puppy only writes that file (SELECT). On a new HOME it holds upstream's `glos-setup` (first-boot welcome and headphone warning), which deletes the file when it ends.
- The fork's Puppy reads `gamelist.xml` (names, descriptions, images). Upstream's Puppy only shows `icons/<game name>.png`.
- Upstream `main` has no time zone setting and shows UTC. The fork has Date & Time. The owner is in Brazil (UTC-3).
- Emulation limits on this hardware: no viable N64/NDS/Dreamcast core (parallel-n64 runs, badly). Half-Life 1 (Xash3D, gles1) and the native SM64 port run well.
