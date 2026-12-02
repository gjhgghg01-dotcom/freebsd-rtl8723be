/* hello_lkpi.c — OOT build-chain proof module (Phase 3 Gate 4).
 * Minimal kmod that links against the in-kernel linuxkpi surface.
 */
#include <sys/cdefs.h>
__FBSDID("$FreeBSD$");

#include <sys/param.h>
#include <sys/kernel.h>
#include <sys/module.h>
#include <sys/systm.h>

/* linuxkpi surface smoke: real compat headers + a real symbol link test */
#include <linux/gfp.h>
#include <linux/slab.h>

static int
hello_lkpi_modevent(module_t mod, int cmd, void *arg)
{
	void *p;

	switch (cmd) {
	case MOD_LOAD:
		p = kzalloc(64, GFP_KERNEL);	/* in-kernel linuxkpi symbol */
		printf("hello_lkpi: LOADED (LINUXKPI_VERSION=70000, "
		    "kzalloc -> %s)\n", p != NULL ? "OK" : "FAIL");
		kfree(p);
		break;
	case MOD_UNLOAD:
		printf("hello_lkpi: UNLOADED clean\n");
		break;
	default:
		return (EOPNOTSUPP);
	}
	return (0);
}

static moduledata_t hello_lkpi_mod = {
	"hello_lkpi",
	hello_lkpi_modevent,
	NULL
};

DECLARE_MODULE(hello_lkpi, hello_lkpi_mod, SI_SUB_DRIVERS, SI_ORDER_MIDDLE);
MODULE_VERSION(hello_lkpi, 1);
