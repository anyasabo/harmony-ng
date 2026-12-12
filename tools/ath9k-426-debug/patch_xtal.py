"""Experiment: the crystal workaround of the stock AR9330 HAL, in ath9k.

Apply after ../ath9k-dbghub/patch_dbghub.py, to a copy of drivers/net/wireless/ath.

The stock Wi-Fi HAL of the Harmony Hub (firmware 4.15.600, ath_hal.ko, ar9300SetResetReg at
.text 0x19654-0x196d8 and 0x1980c-0x19890) does this before each chip reset: if
ar9300TuningCapsParamsGet() (the raw EEPROM byte) < 6, it sets AR_CH0_XTAL (0x16290) CAPINDAC to 0x20, then CAPOUTDAC to
0x20 (two read-modify-writes). ath9k has no such step. This hub's EEPROM (mfg 0x1000) has
params_for_tuning_caps = 0 and featureEnable bit 6 set, so ath9k resets the chip with both crystal
capacitors at 0, then ar9003_hw_prog_ini writes 0x4b (radio table row 0x16290 = 0x4b96210f), then
ar9003_hw_apply_tuning_caps writes 0 again. The crystal is the reference of the CPU and DDR PLLs.

This build does the stock step in ath9k_iowrite32, before the write that starts a chip reset:
AR_RTC_RC (0x7000) with a nonzero value (ath9k_hw_set_reset; a power-on reset ends with it too). The #435 wait stays as it is, so the test changes one thing.

Module parameters (in /sys/module/ath9k/parameters/):
- xtal_war: 1 (default) does the step, 0 does not (the same module as a control).
- xtal_wars: how many times the step ran since the module was loaded.
It also logs each chip reset (trigger, fastcc, full or not) as "ath9k-dbghub: reset ...".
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


WAR = r'''
static unsigned int ar9330_xtal_war = 1;
module_param_named(xtal_war, ar9330_xtal_war, uint, 0644);
MODULE_PARM_DESC(xtal_war, "AR9330: crystal capacitors to 0x20 before each chip reset if the EEPROM value is < 6, as the stock HAL");
static unsigned int ar9330_xtal_wars;
module_param_named(xtal_wars, ar9330_xtal_wars, uint, 0444);
MODULE_PARM_DESC(xtal_wars, "AR9330: crystal workaround runs since load");
unsigned int ar9330_full_resets;	/* writes of radio row 0x16380: one per ar9003_hw_prog_ini */

#define AR9330_XTAL		0x16290
/* AR_RTC_RC(ah) of reg.h on all but the AR9100; init.c does not include reg.h */
#define AR9330_RTC_RC		0x7000
#define AR9330_XTAL_CAPINDAC	0x7f000000
#define AR9330_XTAL_CAPOUTDAC	0x00fe0000

static void ar9330_xtal_caps_war(struct ath_hw *ah, void __iomem *mem)
{
	u32 v;

	/* As the stock ar9300TuningCapsParamsGet (.text 0xe28c: "lbu v0,9520(a0)"): the raw byte,
	 * no mask, no featureEnable check. Before the EEPROM is read (the attach reset) it is 0, so
	 * the step runs there too, as in the stock HAL. */
	if (ah->eeprom.ar9300_eep.baseEepHeader.params_for_tuning_caps[0] >= 6)
		return;
	v = ioread32(mem + AR9330_XTAL);
	v = (v & ~AR9330_XTAL_CAPINDAC) | (0x20 << 24);
	iowrite32(v, mem + AR9330_XTAL);
	dbghub_log(AR9330_XTAL, v);
	v = ioread32(mem + AR9330_XTAL);
	v = (v & ~AR9330_XTAL_CAPOUTDAC) | (0x20 << 17);
	iowrite32(v, mem + AR9330_XTAL);
	dbghub_log(AR9330_XTAL, v);
	ar9330_xtal_wars++;
}
'''

edit("init.c", "\nstatic void ath9k_iowrite32(void *hw_priv, u32 val, u32 reg_offset)\n",
     WAR + "\nstatic void ath9k_iowrite32(void *hw_priv, u32 val, u32 reg_offset)\n")
edit("init.c", """	bool settle = ar9330_radio_settle_reg(ah, reg_offset);

	if (NR_CPUS > 1 && ah->config.serialize_regmode == SER_REG_MODE_ON) {""",
     """	bool settle = ar9330_radio_settle_reg(ah, reg_offset);

	/* Only AR_RTC_RC: there the RTC is on (ath9k_hw_set_reset, after force wake). A power-on
	 * reset (AR_RTC_RESET = 0) can come from full sleep, where 0x16290 cannot be read, and it
	 * ends with ath9k_hw_set_reset(WARM), which passes here. */
	if (AR_SREV_9330(ah) && READ_ONCE(ar9330_xtal_war) && reg_offset == AR9330_RTC_RC && val)
		ar9330_xtal_caps_war(ah, sc->mem);
	if (reg_offset == 0x16380)
		ar9330_full_resets++;
	if (NR_CPUS > 1 && ah->config.serialize_regmode == SER_REG_MODE_ON) {""")

edit("main.c", "static int ath_reset_internal(", "static noinline int ath_reset_internal(")
edit("main.c", """	ath9k_hw_kill_interrupts(sc->sc_ah);
	set_bit(ATH_OP_HW_RESET, &common->op_flags);
	ieee80211_queue_work(sc->hw, &sc->hw_reset_work);""", """	pr_info("ath9k-dbghub: queue_reset type %d\\n", type);
	ath9k_hw_kill_interrupts(sc->sc_ah);
	set_bit(ATH_OP_HW_RESET, &common->op_flags);
	ieee80211_queue_work(sc->hw, &sc->hw_reset_work);""")
edit("main.c", """	r = ath9k_hw_reset(ah, hchan, caldata, fastcc);
	if (r) {""", """	{
		extern unsigned int ar9330_full_resets;
		unsigned int f0 = ar9330_full_resets;

		r = ath9k_hw_reset(ah, hchan, caldata, fastcc);
		pr_info("ath9k-dbghub: reset %u MHz fastcc %d offchannel %d full %u caller %px\\n",
			hchan->channel, fastcc, sc->cur_chan->offchannel, ar9330_full_resets - f0,
			__builtin_return_address(0));
	}
	if (r) {""")
