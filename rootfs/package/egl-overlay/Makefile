# libEGL-overlay.so.1, the libEGL apps load (egl.c). The empty libEGL-driver.so.1 built here only gives it its
# dependency on the driver's EGL, which post-build.sh and gpu-driver.sh link under that name.
CC ?= cc
CFLAGS ?= -O2

all: libEGL-overlay.so.1

libEGL-driver.so.1:
	$(CC) -shared -nostdlib -Wl,-soname,libEGL-driver.so.1 -o $@ -x c /dev/null

libEGL-overlay.so.1: egl.c hud.c graphs.c font.h overlay.h libEGL-driver.so.1
	$(CC) $(CFLAGS) -std=gnu11 -Wall -fPIC -fvisibility=hidden -shared -Wl,-soname,libEGL.so.1 \
		-o $@ egl.c hud.c graphs.c $(LDFLAGS) -Wl,--no-as-needed ./libEGL-driver.so.1 -Wl,--as-needed -lm

# OV_PROFILE: the overlay pass's time on stderr, every 300 frames (a test build)
libEGL-overlay-profile.so.1: egl.c hud.c graphs.c font.h overlay.h libEGL-driver.so.1
	$(CC) $(CFLAGS) -DOV_PROFILE -std=gnu11 -Wall -fPIC -fvisibility=hidden -shared -Wl,-soname,libEGL.so.1 \
		-o $@ egl.c hud.c graphs.c $(LDFLAGS) -Wl,--no-as-needed ./libEGL-driver.so.1 -Wl,--as-needed -lm

clean:
	rm -f libEGL-overlay.so.1 libEGL-overlay-profile.so.1 libEGL-driver.so.1
