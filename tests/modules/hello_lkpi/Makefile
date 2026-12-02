# OOT kmod build proof against the installed /usr/src (no buildworld).
SYSDIR?=/usr/src/sys
KMOD=	hello_lkpi
SRCS=	hello_lkpi.c

# NOTE: bsd.kmod.mk includes ${SYSDIR}/conf/kmod.opts.mk itself; do NOT
# include kmod.opts.mk explicitly (it is not on the .include path here).

CFLAGS+=	${LINUXKPI_INCLUDES}
CFLAGS+=	-DLINUXKPI_VERSION=70000
CFLAGS+=	-I${SYSDIR}/compat/linuxkpi/common/include

.include <bsd.kmod.mk>
