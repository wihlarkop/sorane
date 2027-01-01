################################################################################
#
# discweb
#
################################################################################

DISCWEB_VERSION = 0.1
DISCWEB_SITE = $(BR2_EXTERNAL_DISC_PATH)/src/discweb
DISCWEB_SITE_METHOD = local
DISCWEB_LICENSE = GPL-3.0+
DISCWEB_DEPENDENCIES = libdisc libmpdclient

define DISCWEB_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D) clean
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)
endef

define DISCWEB_INSTALL_TARGET_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D) DESTDIR=$(TARGET_DIR) install
endef

$(eval $(generic-package))
