ORCA_CORE_VERSION = 1
ORCA_CORE_SITE = $(ORCA_CORE_SOURCE)
ORCA_CORE_SITE_METHOD = local
# The repository has not assigned a general ORCA userspace distribution license.
ORCA_CORE_LICENSE = NOASSERTION
ORCA_CORE_INSTALL_STAGING = YES

define ORCA_CORE_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)/core \
		BUILD_DIR=$(@D)/build CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"
endef

define ORCA_CORE_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/build/orca-power $(TARGET_DIR)/usr/bin/orca-power
endef

define ORCA_CORE_INSTALL_STAGING_CMDS
	$(INSTALL) -D -m 0644 $(@D)/build/liborca-core.a $(STAGING_DIR)/usr/lib/liborca-core.a
	$(INSTALL) -D -m 0644 $(@D)/framework/include/orca/power.h $(STAGING_DIR)/usr/include/orca/power.h
endef

$(eval $(generic-package))
