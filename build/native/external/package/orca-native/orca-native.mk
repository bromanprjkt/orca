ORCA_NATIVE_VERSION = 1
ORCA_NATIVE_SITE = $(ORCA_CORE_SOURCE)
ORCA_NATIVE_SITE_METHOD = local
ORCA_NATIVE_LICENSE = NOASSERTION, GPL-2.0-only (radio-mdt-validate)
ORCA_NATIVE_LICENSE_FILES = LICENSES/GPL-2.0
ORCA_NATIVE_INSTALL_STAGING = YES
ORCA_NATIVE_DEPENDENCIES = host-rustc orca-core orca-graphics

ifeq ($(BR2_PACKAGE_ORCA_NATIVE_GPU),y)
ORCA_NATIVE_DEPENDENCIES += host-pkgconf libdrm lvm2 mesa3d openssl
ORCA_NATIVE_GPU_OPTIONS = ORCA_GPU=1 PKG_CONFIG="$(PKG_CONFIG_HOST_BINARY)"
ORCA_NATIVE_GPU_SYSTEM_OPTIONS = ORCA_GPU_FIRMWARE=1 PKG_CONFIG="$(PKG_CONFIG_HOST_BINARY)"
define ORCA_NATIVE_INSTALL_GPU_FIRMWARE
	$(INSTALL) -D -m 0755 $(@D)/build/system/gpu-vendor-table $(TARGET_DIR)/usr/libexec/orca/gpu-vendor-table
	$(INSTALL) -D -m 0644 $(@D)/system/native/firmware/qcom/a630_sqe.fw $(TARGET_DIR)/usr/lib/firmware/qcom/a630_sqe.fw
	$(INSTALL) -d $(TARGET_DIR)/usr/share/licenses/orca-firmware $(TARGET_DIR)/usr/lib/firmware/qcom/xiaomi/topaz
	$(INSTALL) -m 0644 $(@D)/system/native/firmware/qcom-firmware-*.txt $(TARGET_DIR)/usr/share/licenses/orca-firmware/
	for name in a610_zap.mdt $$(seq -f 'a610_zap.b%02g' 0 31); do \
		ln -snf /run/orca/device-firmware/image/$$name $(TARGET_DIR)/usr/lib/firmware/qcom/xiaomi/topaz/$$name; \
	done
endef
else
ORCA_NATIVE_GPU_OPTIONS = ORCA_GPU=0
ORCA_NATIVE_GPU_SYSTEM_OPTIONS = ORCA_GPU_FIRMWARE=0
endif

define ORCA_NATIVE_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)/runtime \
		BUILD_DIR=$(@D)/build/runtime RUSTC=$(HOST_DIR)/bin/rustc RUST_TARGET=$(RUSTC_TARGET_NAME) \
		RUSTFLAGS="$(ORCA_RUSTFLAGS)" CFLAGS="$(TARGET_CFLAGS)" CXXFLAGS="$(TARGET_CXXFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)/graphics/native \
		BUILD_DIR=$(@D)/build/surface $(ORCA_NATIVE_GPU_OPTIONS) \
		CFLAGS="$(TARGET_CFLAGS)" CXXFLAGS="$(TARGET_CXXFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)/ui/native \
		BUILD_DIR=$(@D)/build/ui GRAPHICS_DIR=$(STAGING_DIR)/usr/lib \
		SURFACE_DIR=$(@D)/build/surface RUNTIME_DIR=$(@D)/build/runtime \
		CORE_DIR=$(STAGING_DIR)/usr/lib CFLAGS="$(TARGET_CFLAGS)" CXXFLAGS="$(TARGET_CXXFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)/applications/native \
		BUILD_DIR=$(@D)/build/applications UI_DIR=$(@D)/build/ui \
		GRAPHICS_DIR=$(STAGING_DIR)/usr/lib SURFACE_DIR=$(@D)/build/surface \
		CFLAGS="$(TARGET_CFLAGS)" CXXFLAGS="$(TARGET_CXXFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"
	$(TARGET_MAKE_ENV) $(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)/system/native \
		BUILD_DIR=$(@D)/build/system $(ORCA_NATIVE_GPU_SYSTEM_OPTIONS) \
		CFLAGS="$(TARGET_CFLAGS)" CXXFLAGS="$(TARGET_CXXFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"
endef

define ORCA_NATIVE_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/build/surface/orca-compositor $(TARGET_DIR)/usr/bin/orca-compositor
	$(INSTALL) -D -m 0755 $(@D)/build/ui/orca-system-ui $(TARGET_DIR)/usr/bin/orca-system-ui
	$(INSTALL) -D -m 0755 $(@D)/build/applications/org.orca.calculator/orca-calculator \
		$(TARGET_DIR)/usr/lib/orca/applications/org.orca.calculator/orca-calculator
	$(INSTALL) -D -m 0644 $(@D)/build/applications/org.orca.calculator/application.conf \
		$(TARGET_DIR)/usr/lib/orca/applications/org.orca.calculator/application.conf
	$(INSTALL) -D -m 0755 $(@D)/build/applications/org.orca.terminal/orca-terminal \
		$(TARGET_DIR)/usr/lib/orca/applications/org.orca.terminal/orca-terminal
	$(INSTALL) -D -m 0644 $(@D)/build/applications/org.orca.terminal/application.conf \
		$(TARGET_DIR)/usr/lib/orca/applications/org.orca.terminal/application.conf
	$(INSTALL) -D -m 0755 $(@D)/build/system/topaz-session $(TARGET_DIR)/usr/libexec/orca/topaz-session
	$(INSTALL) -D -m 0755 $(@D)/system/native/topaz-init.sh $(TARGET_DIR)/usr/libexec/orca/topaz-init
	$(INSTALL) -D -m 0755 $(@D)/system/native/topaz-service $(TARGET_DIR)/etc/init.d/orca-topaz
	$(INSTALL) -D -m 0755 $(@D)/build/system/usb-debug $(TARGET_DIR)/usr/libexec/orca/usb-debug
	$(INSTALL) -D -m 0755 $(@D)/system/native/usb-log.sh $(TARGET_DIR)/usr/libexec/orca/usb-log
	$(INSTALL) -D -m 0755 $(@D)/system/native/topaz-debug.sh $(TARGET_DIR)/usr/libexec/orca/topaz-debug
	$(INSTALL) -D -m 0755 $(@D)/system/native/topaz-debug-service $(TARGET_DIR)/etc/init.d/orca-native-debug
	$(INSTALL) -D -m 0755 $(@D)/system/native/gpu-firmware.sh $(TARGET_DIR)/usr/libexec/orca/gpu-firmware
	$(INSTALL) -D -m 0755 $(@D)/system/native/gpu-firmware-service $(TARGET_DIR)/etc/init.d/orca-gpu-firmware
	$(INSTALL) -D -m 0755 $(@D)/build/system/radio-mdt-validate $(TARGET_DIR)/usr/libexec/orca/radio-mdt-validate
	$(INSTALL) -D -m 0755 $(@D)/system/native/radio-firmware.sh $(TARGET_DIR)/usr/libexec/orca/radio-firmware
	$(INSTALL) -D -m 0755 $(@D)/system/native/radio-service $(TARGET_DIR)/etc/init.d/orca-radio
	$(INSTALL) -d $(TARGET_DIR)/usr/lib/firmware/qcom/xiaomi/topaz
	for name in modem.mdt $$(seq -f 'modem.b%02g' 0 99); do \
		ln -snf /run/orca/radio-firmware/image/$$name $(TARGET_DIR)/usr/lib/firmware/qcom/xiaomi/topaz/$$name; \
	done
	$(ORCA_NATIVE_INSTALL_GPU_FIRMWARE)
endef

define ORCA_NATIVE_INSTALL_STAGING_CMDS
	$(INSTALL) -D -m 0644 $(@D)/build/runtime/liborca-runtime.a $(STAGING_DIR)/usr/lib/liborca-runtime.a
	$(INSTALL) -D -m 0644 $(@D)/build/surface/liborca-surface.a $(STAGING_DIR)/usr/lib/liborca-surface.a
	$(INSTALL) -D -m 0644 $(@D)/build/ui/liborca-ui.a $(STAGING_DIR)/usr/lib/liborca-ui.a
	$(INSTALL) -D -m 0644 $(@D)/framework/include/orca/application.h $(STAGING_DIR)/usr/include/orca/application.h
	$(INSTALL) -D -m 0644 $(@D)/framework/include/orca/surface.h $(STAGING_DIR)/usr/include/orca/surface.h
	$(INSTALL) -D -m 0644 $(@D)/framework/include/orca/ui.h $(STAGING_DIR)/usr/include/orca/ui.h
endef

$(eval $(generic-package))
