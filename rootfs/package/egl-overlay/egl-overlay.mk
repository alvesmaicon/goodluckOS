################################################################################
#
# egl-overlay
#
################################################################################

EGL_OVERLAY_SITE = $(EGL_OVERLAY_PKGDIR)
EGL_OVERLAY_SITE_METHOD = local
EGL_OVERLAY_DEPENDENCIES = mesa3d
EGL_OVERLAY_LICENSE = MIT (font.h)

define EGL_OVERLAY_BUILD_CMDS
	$(MAKE) -C $(@D) CC="$(TARGET_CC)" CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"
endef

# post-build.sh puts it in front of Mesa's libEGL
define EGL_OVERLAY_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/libEGL-overlay.so.1 $(TARGET_DIR)/usr/lib/libEGL-overlay.so.1
endef

$(eval $(generic-package))
