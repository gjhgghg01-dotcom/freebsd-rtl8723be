# Phase 4 evidence — OOT `if_rtlwifi.ko` port (2026-11-25)

All outputs here are REAL command results from the FreeBSD 15.1 VM
(15.1-RELEASE releng/15.1-n283562-96841ea08dcf GENERIC, via
`sh scripts/vm/ssh.sh`) or from the host, unless a file says otherwise.

| File | What it proves |
|---|---|
| `build_load_unload.md` | `make -j2` links `if_rtlwifi.ko`; `kldload` rc=0; `kldstat`; all 10 module sysctls with their live values; clean `kldunload` |
| `dmesg_clean.md` | after `dmesg -c`, a load/unload pair produces NO kernel messages — expected, because no `10ec:b723` device exists until the Phase-5 simulator |
| `param_binding_proof.md` | `compat.linuxkpi.ant_sel=2` / `.msi=1` in `/boot/loader.conf` reach the LIVE `rtl8723be_mod_params` fields (sysctls read 2/1, not the 0/0 struct defaults) and the sysctl description is the upstream `MODULE_PARM_DESC` string |
| `t1_output.txt` | host-side T1 suite green (constants/layout + Makefile invariants), no VM, no FreeBSD headers |
| `review_claims.md` | the 8 claims sent to the two review families |
| `rev_deepseek.txt` / `rev_glm.txt` | verbatim verdicts from DeepSeek `code_architect` and GLM `wus_fast_mimo` (2 independent families) |

Resolution of every SUSPECT is in `docs/LEDGER.md` §Phase 4 review record;
the ones that were refuted (C2, C3, C6) were refuted with live output, a
mechanical field comparison, or compile-time `_Static_assert`s — not opinion.

Build loop for reproducing: `sh scripts/vm/sync_src.sh build`
(tars `src/` into `/root/rtlwifi-oot/src` in the guest and runs `make -j2`).
