################################################################################
#
# discbeam
#
################################################################################

DISCBEAM_VERSION = 0.1
DISCBEAM_SITE = $(BR2_EXTERNAL_DISC_PATH)/src/beam
DISCBEAM_SITE_METHOD = local
DISCBEAM_LICENSE = GPL-3.0+
DISCBEAM_DEPENDENCIES = libdisc openssl libmpdclient

define DISCBEAM_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D) clean
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)
endef

define DISCBEAM_INSTALL_TARGET_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D) DESTDIR=$(TARGET_DIR) install
endef

$(eval $(generic-package))
