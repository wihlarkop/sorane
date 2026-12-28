################################################################################
#
# libfreeaptx
#
################################################################################

LIBFREEAPTX_VERSION = 0.1.1
LIBFREEAPTX_SITE = $(call github,regularhunter,libfreeaptx,$(LIBFREEAPTX_VERSION))
LIBFREEAPTX_LICENSE = LGPL-2.1+
LIBFREEAPTX_LICENSE_FILES = COPYING
LIBFREEAPTX_INSTALL_STAGING = YES

# Built directly from freeaptx.c so Buildroot's target ABI flags are always used.
define LIBFREEAPTX_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) \
		-fPIC -shared -Wl,-soname,libfreeaptx.so.0 \
		-I$(@D) $(@D)/freeaptx.c -o $(@D)/libfreeaptx.so.0
endef

define LIBFREEAPTX_INSTALL_STAGING_CMDS
	$(INSTALL) -D -m 0755 $(@D)/libfreeaptx.so.0 $(STAGING_DIR)/usr/lib/libfreeaptx.so.0
	ln -sf libfreeaptx.so.0 $(STAGING_DIR)/usr/lib/libfreeaptx.so
	$(INSTALL) -D -m 0644 $(@D)/freeaptx.h $(STAGING_DIR)/usr/include/freeaptx.h
	$(INSTALL) -d $(STAGING_DIR)/usr/lib/pkgconfig
	printf 'prefix=/usr\nexec_prefix=$${prefix}\nlibdir=$${exec_prefix}/lib\nincludedir=$${prefix}/include\n\nName: libfreeaptx\nDescription: Free implementation of Audio Processing Technology codec (aptX)\nVersion: %s\nLibs: -L$${libdir} -lfreeaptx\nCflags: -I$${includedir}\n' \
		'$(LIBFREEAPTX_VERSION)' > $(STAGING_DIR)/usr/lib/pkgconfig/libfreeaptx.pc
endef

define LIBFREEAPTX_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/libfreeaptx.so.0 $(TARGET_DIR)/usr/lib/libfreeaptx.so.0
endef

$(eval $(generic-package))
