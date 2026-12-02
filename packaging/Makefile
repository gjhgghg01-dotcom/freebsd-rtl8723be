# FreeBSD port skeleton for the out-of-tree rtlwifi/rtl8723be driver.
#
# This is a *kld* port (USES=kmod) that builds the module from the project's
# own distfile rather than from a kernel source import, which is what makes it
# out-of-tree.  The port is deliberately thin: it runs the same `make` the
# in-guest build loop runs (src/Makefile -> bsd.kmod.mk + LINUXKPI_INCLUDES).
#
# Build/test it with:  make package && pkg add -f work/pkg/*.pkg
# (packaging/build_pkg.sh does the equivalent without a ports tree checkout.)

PORTNAME=	rtl8723be-kmod
PORTVERSION=	0.2.0
CATEGORIES=	net kld
MASTER_SITES=	# local distfile: the project tree

MAINTAINER=	dev@localhost
COMMENT=	Out-of-tree rtlwifi/rtl8723be 802.11n PCIe driver (linuxkpi)
WWW=		https://www.freebsd.org/

LICENSE=	GPLv2

USES=		kmod
USE_GCC=	no

# rtlwifi/rtl8723befw_36.bin is loaded with request_firmware(): the driver
# does not embed it.  On a stock system the firmware ships with the
# wifi-firmware-kmod ports; this port only declares the runtime expectation.
RUN_DEPENDS=	${LOCALBASE}/share/licenses/wifi-firmware-kmod/rtlwifi-license:net/wifi-firmware-kmod

WRKSRC=		${WRKDIR}/src

do-build:
	cd ${WRKSRC} && ${MAKE} -j${MAKE_JOBS_NUMBER}

do-install:
	${MKDIR} ${STAGEDIR}/boot/modules
	${INSTALL_KLD} ${WRKSRC}/if_rtlwifi.ko \
	    ${STAGEDIR}/boot/modules/rtl8723be.ko

.include <bsd.port.mk>
