################################################################################
#
# sorane-verify
#
################################################################################

SORANE_VERIFY_VERSION = 0.1
SORANE_VERIFY_SITE = $(BR2_EXTERNAL_DISC_PATH)/src/ota/verify
SORANE_VERIFY_SITE_METHOD = local
SORANE_VERIFY_LICENSE = GPL-3.0+
SORANE_VERIFY_DEPENDENCIES = libsorane openssl

define SORANE_VERIFY_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D) clean
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)
endef

define SORANE_VERIFY_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/sorane-verify $(TARGET_DIR)/usr/libexec/discfw/sorane-verify
endef

$(eval $(generic-package))
