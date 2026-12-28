################################################################################
#
# soranectl
#
################################################################################

SORANECTL_VERSION = 0.1
SORANECTL_SITE = $(BR2_EXTERNAL_DISC_PATH)/src/soranectl
SORANECTL_SITE_METHOD = local
SORANECTL_LICENSE = GPL-3.0+
SORANECTL_DEPENDENCIES = libdisc

define SORANECTL_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D) clean
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)
endef

define SORANECTL_INSTALL_TARGET_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D) DESTDIR=$(TARGET_DIR) install
endef

$(eval $(generic-package))
