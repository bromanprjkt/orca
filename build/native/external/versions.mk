# Keep ORCA's selected OpenRC source version and use the matching Meson options.
# The pinned Buildroot recipe targets 0.56 and its patch series is incompatible.
override OPENRC_VERSION = 0.64.3
override OPENRC_PKGDIR = $(BR2_EXTERNAL_ORCA_PATH)/package/openrc
override OPENRC_CONF_OPTS = -Dpkgconfig=false -Dsysvinit=false \
	-Dbranding='"ORCA"' -Daudit=disabled -Dbash-completions=false \
	-Dzsh-completions=false -Dselinux=disabled -Dpam=false -Duucp_group=root -Dagetty=[]
# ORCA provides its own BusyBox init/OpenRC integration and runs no SysV scripts.
override OPENRC_POST_INSTALL_TARGET_HOOKS = OPENRC_NO_KBD
# The console has no set-id applets or interactive root login. The stock
# fakeroot permission table would otherwise make BusyBox setuid at image time.
override BUSYBOX_PERMISSIONS = /bin/busybox f 0755 0 0 - - - - -
