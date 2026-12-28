################################################################################
#
# libsorane
#
################################################################################

LIBSORANE_VERSION = 0.1
LIBSORANE_SITE = $(BR2_EXTERNAL_DISC_PATH)/src/sorane
LIBSORANE_SITE_METHOD = local
LIBSORANE_LICENSE = GPL-3.0+
LIBSORANE_INSTALL_STAGING = YES
LIBSORANE_INSTALL_TARGET = NO

define LIBSORANE_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D) clean
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)
endef

define LIBSORANE_INSTALL_STAGING_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D) DESTDIR=$(STAGING_DIR) install-staging
endef

$(eval $(generic-package))
