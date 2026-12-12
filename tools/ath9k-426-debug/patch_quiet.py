"""Experiment: an AR9330 radio write whose wait touches no RAM.

Apply after ../ath9k-dbghub/patch_dbghub.py, to a copy of drivers/net/wireless/ath.

Evidence (todo/harmony-ng/upstream-report-rx-panic.md): just after a write to the AR9330 radio
registers 0x16380-0x163ac, loads and instruction fetches from RAM return wrong words for a short
time. The #435 wait is a call to __udelay after the read-back, so it fetches code from RAM in that
window. Three ring dumps show the crash in that call, or a wrong table value between two writes.

This build does each write in that range in ar9330_radio_write_quiet():
- interrupts off, so no handler runs in the window;
- the function's own code is loaded into the instruction cache first (CACHE Fill_I), before the
  write;
- the read-back and the wait use only the register (uncached, on the AHB) and the CP0 count
  register, with the values in CPU registers.
Thus nothing between the write and the end of the wait is fetched or loaded from RAM, if the
compiler keeps the loop free of loads and stores (build.sh prints the disassembly to check).

Module parameters (in /sys/module/ath9k/parameters/):
- radio_quiet_us: the wait in microseconds (default 100, as in #435).
- radio_quiet_writes: the number of quiet writes since the module was loaded (about 12 for each
  full chip reset), to see how often ar9003_hw_prog_ini writes the radio table.
"""

import pathlib
import sys

ATH = pathlib.Path(sys.argv[1])


def edit(name: str, old: str, new: str) -> None:
    p = ATH / "ath9k" / name
    s = p.read_text()
    if s.count(old) != 1:
        raise SystemExit(f"{name}: anchor found {s.count(old)} times: {old[:60]!r}")
    p.write_text(s.replace(old, new))


QUIET = r'''
#include <asm/cacheops.h>
#include <asm/mipsregs.h>
#include <asm/time.h>

static unsigned int ar9330_quiet_us = AR9330_RADIO_SETTLE_US;
module_param_named(radio_quiet_us, ar9330_quiet_us, uint, 0644);
MODULE_PARM_DESC(radio_quiet_us, "AR9330 radio write: wait after the read-back, in us (max 1000)");
unsigned int ar9330_quiet_writes;
module_param_named(radio_quiet_writes, ar9330_quiet_writes, uint, 0444);
MODULE_PARM_DESC(radio_quiet_writes, "AR9330 radio write: quiet writes since load");

/* The wait runs with interrupts off: clamp it, so that a large value in sysfs cannot overflow the
 * count or stop the CPU for seconds. */
#define AR9330_QUIET_MAX_US	1000

/*
 * One asm block, so that the compiler cannot put a load, a store or a call (all of iowrite32(),
 * __raw_writel() and local_irq_save() became calls to out-of-line helpers in this module) between
 * the store and the end of the wait. The same technique as arch/mips/alchemy/common/sleeper.S:
 * load the lines from label 1 to label 2 into the I-cache with CACHE Fill_I, then run them.
 * In the window: sync (drain the write buffer, also the store of ar9330_quiet_writes), the store,
 * sync, the uncached read-back, and a loop on CP0 Count. No load or store to RAM, no call.
 * Known limits: the fill of the last line can still be open at the first sync (the 24K manual does
 * not say that SYNC waits for a CACHE Fill); the fetch unit can fetch the return target in the
 * caller early; DMA masters (Ethernet, USB) still use RAM. Thus this tests only the CPU side.
 */
static noinline notrace void ar9330_radio_write_quiet(void __iomem *addr, u32 val)
{
	u32 us = min(READ_ONCE(ar9330_quiet_us), (unsigned int)AR9330_QUIET_MAX_US);
	u32 cycles = us * (mips_hpt_frequency / 1000000);
	unsigned long status, p, end, t, start;

	ar9330_quiet_writes++;
	__asm__ __volatile__(
		".set push\n\t.set noreorder\n\t.set mips32r2\n\t"
		"di %[st]\n\tehb\n\t"
		"la %[p], 1f\n\t"
		"la %[end], 2f\n\t"
		"ins %[p], $0, 0, 5\n"
		"3:\tcache %[fill], 0(%[p])\n\t"
		"sltu %[t], %[p], %[end]\n\t"
		"bnez %[t], 3b\n\t"
		" addiu %[p], %[p], 32\n"
		"1:\tsync\n\t"
		"sw %[val], 0(%[addr])\n\t"
		"sync\n\t"
		"lw %[t], 0(%[addr])\n\t"
		"mfc0 %[start], $9\n"
		"4:\tmfc0 %[t], $9\n\t"
		"subu %[t], %[t], %[start]\n\t"
		"sltu %[t], %[t], %[cyc]\n\t"
		"bnez %[t], 4b\n\t"
		" andi %[t], %[st], 1\n\t"
		"beqz %[t], 2f\n\t"
		" nop\n\t"
		"ei\n\tehb\n"
		"2:\n\t.set pop"
		: [st] "=&r"(status), [p] "=&r"(p), [end] "=&r"(end), [t] "=&r"(t), [start] "=&r"(start)
		: [val] "r"(val), [addr] "r"(addr), [cyc] "r"(cycles), [fill] "i"(Fill_I)
		: "memory");
}
'''

edit("init.c", "\nstatic void ath9k_iowrite32(void *hw_priv, u32 val, u32 reg_offset)\n",
     QUIET + "\nstatic void ath9k_iowrite32(void *hw_priv, u32 val, u32 reg_offset)\n")
edit("init.c", """	bool settle = ar9330_radio_settle_reg(ah, reg_offset);

	if (NR_CPUS > 1 && ah->config.serialize_regmode == SER_REG_MODE_ON) {""",
     """	bool settle = ar9330_radio_settle_reg(ah, reg_offset);

	if (settle) {
		ar9330_radio_write_quiet(addr, val);
		dbghub_log(reg_offset, val);
		return;
	}
	if (NR_CPUS > 1 && ah->config.serialize_regmode == SER_REG_MODE_ON) {""")
edit("init.c", """	} else
		iowrite32(val, addr);
	if (settle)
		ar9330_radio_settle(addr);
	dbghub_log(reg_offset, val);""", """	} else
		iowrite32(val, addr);
	dbghub_log(reg_offset, val);""")
edit("init.c", """	iowrite32(val, addr);
	if (settle)
		ar9330_radio_settle(addr);
	dbghub_log(reg_offset | 0x80000000, val);""",
     """	if (settle)
		ar9330_radio_write_quiet(addr, val);
	else
		iowrite32(val, addr);
	dbghub_log(reg_offset | 0x80000000, val);""")

# Log each chip reset: who asked (ath9k_queue_reset type, or the caller of ath_reset_internal),
# fastcc, and whether it was a full reset (quiet radio writes happened). Outside the window.
edit("main.c", """	ath9k_hw_kill_interrupts(sc->sc_ah);
	set_bit(ATH_OP_HW_RESET, &common->op_flags);
	ieee80211_queue_work(sc->hw, &sc->hw_reset_work);""", """	pr_info("ath9k-dbghub: queue_reset type %d\\n", type);
	ath9k_hw_kill_interrupts(sc->sc_ah);
	set_bit(ATH_OP_HW_RESET, &common->op_flags);
	ieee80211_queue_work(sc->hw, &sc->hw_reset_work);""")
edit("main.c", """	r = ath9k_hw_reset(ah, hchan, caldata, fastcc);
	if (r) {""", """	{
		extern unsigned int ar9330_quiet_writes;
		unsigned int w0 = ar9330_quiet_writes;

		r = ath9k_hw_reset(ah, hchan, caldata, fastcc);
		pr_info("ath9k-dbghub: reset %u MHz fastcc %d offchannel %d radio writes %u caller %px\\n",
			hchan->channel, fastcc, sc->cur_chan->offchannel, ar9330_quiet_writes - w0,
			__builtin_return_address(0));
	}
	if (r) {""")
