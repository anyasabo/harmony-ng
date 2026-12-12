"""Debug only: add the harmony-dbghub instrumentation to a copy of drivers/net/wireless/ath.

Usage: python3 patch_dbghub.py ATH_DIR
- ath9k/init.c: a ring of the last 64 register writes (cycle counter, register, value), printed
  by a panic notifier and by ath9k_dbghub_dump().
- ath9k/recv.c: before ath9k_hw_process_rxdesc_edma(), check skb->data and bf->bf_mpdu. On a bad
  value, print the cached, re-read and uncached values and the ring, then go on with the re-read
  value (the issue #426 records show loads that are wrong once and right a moment later).
"""
import pathlib
import sys

ath9k = pathlib.Path(sys.argv[1]) / "ath9k"


def edit(name, old, new):
    p = ath9k / name
    s = p.read_text()
    if s.count(old) != 1:
        sys.exit(f"{name}: anchor found {s.count(old)} times: {old[:60]!r}")
    p.write_text(s.replace(old, new))


RING = r'''
/* harmony-dbghub (debug only): the last register writes, printed on a panic or a bad rx skb */
#include <linux/panic_notifier.h>
#include <linux/timex.h>
#define DBGHUB_N 64
struct dbghub_w {
	u32 cyc;
	u32 reg;
	u32 val;
};
static struct dbghub_w dbghub_ring[DBGHUB_N];
static unsigned int dbghub_pos;

static void dbghub_log(u32 reg, u32 val)
{
	unsigned long flags;
	struct dbghub_w *e;

	local_irq_save(flags);
	e = &dbghub_ring[dbghub_pos++ % DBGHUB_N];
	e->cyc = (u32)get_cycles();
	e->reg = reg;
	e->val = val;
	local_irq_restore(flags);
}

void ath9k_dbghub_dump(const char *why)
{
	unsigned int i, p = READ_ONCE(dbghub_pos);

	pr_emerg("ath9k-dbghub: %s: now %08x, writes %u, the last %u (cycles at 200 MHz):\n",
		 why, (u32)get_cycles(), p, DBGHUB_N);
	for (i = 0; i < DBGHUB_N; i++) {
		struct dbghub_w *e = &dbghub_ring[(p + i) % DBGHUB_N];

		pr_emerg("ath9k-dbghub: %08x %08x=%08x\n", e->cyc, e->reg, e->val);
	}
}

static int dbghub_panic(struct notifier_block *nb, unsigned long ev, void *p)
{
	ath9k_dbghub_dump("panic");
	return NOTIFY_DONE;
}

static struct notifier_block dbghub_nb = { .notifier_call = dbghub_panic };

static void ath9k_iowrite32(void *hw_priv, u32 val, u32 reg_offset)
'''

edit("init.c", "\nstatic void ath9k_iowrite32(void *hw_priv, u32 val, u32 reg_offset)\n", RING)
edit("init.c", """		iowrite32(val, addr);
	if (settle)
		ar9330_radio_settle(addr);
}
""", """		iowrite32(val, addr);
	if (settle)
		ar9330_radio_settle(addr);
	dbghub_log(reg_offset, val);
}
""")
edit("init.c", """	iowrite32(val, addr);
	if (settle)
		ar9330_radio_settle(addr);

	return val;
""", """	iowrite32(val, addr);
	if (settle)
		ar9330_radio_settle(addr);
	dbghub_log(reg_offset | 0x80000000, val);	/* bit 31: read-modify-write */

	return val;
""")
edit("init.c", """	dmi_check_system(ath9k_quirks);

	return 0;
""", """	dmi_check_system(ath9k_quirks);
	atomic_notifier_chain_register(&panic_notifier_list, &dbghub_nb);

	return 0;
""")
edit("init.c", """	is_ath9k_unloaded = true;
""", """	is_ath9k_unloaded = true;
	atomic_notifier_chain_unregister(&panic_notifier_list, &dbghub_nb);
""")

edit("recv.c", '#include "ar9003_mac.h"\n', '''#include "ar9003_mac.h"
#include <asm/addrspace.h>

void ath9k_dbghub_dump(const char *why);
''')
edit("recv.c", """	ret = ath9k_hw_process_rxdesc_edma(ah, rs, skb->data);
	if (ret == -EINPROGRESS) {""", """	{
		void *data = READ_ONCE(skb->data);

		if (unlikely(!data || bf->bf_mpdu != skb)) {
			void *again = READ_ONCE(skb->data);
			u32 unc = READ_ONCE(*(u32 *)CKSEG1ADDR((unsigned long)&skb->data));

			pr_emerg("ath9k-dbghub: rx skb %px data %px again %px uncached %08x bf %px mpdu %px\\n",
				 skb, data, again, unc, bf, bf->bf_mpdu);
			ath9k_dbghub_dump("rx skb");
			data = again;
		}
		ret = ath9k_hw_process_rxdesc_edma(ah, rs, data);
	}
	if (ret == -EINPROGRESS) {""")
print("patched", ath9k)
