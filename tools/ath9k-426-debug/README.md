# ath9k debug patches for issue #426 (not for a release)

These scripts change a copy of `drivers/net/wireless/ath` to make the debug modules that I used on my Hub for #426. Each script edits the C files in place. They are not part of a release.

Base: the kwork tree of a `build_kernel6.sh` build of this branch (`9eaf5b40` with the #435 wait, `ac17986f`), before patch 0006.

| Script | What it adds |
|---|---|
| `patch_dbghub.py` | A ring of the last 64 register writes, printed by a panic notifier. A check of `skb->data` before each receive descriptor. Apply this one first. |
| `patch_quiet.py` | A radio write for `0x16380` to `0x163ac` with interrupts off, its code loaded into the instruction cache first, and a wait that reads only the register and the CP0 Count register. Parameters `radio_quiet_us`, `radio_quiet_writes`. |
| `patch_xtal.py` | The crystal step of the stock HAL, in `ath9k_iowrite32` before a nonzero `AR_RTC_RC` write. Parameter `xtal_war` (1 = step, 0 = no step) turns it on or off, and `xtal_wars` counts the steps. It logs each chip reset as `ath9k-dbghub: reset ...`. |

Use:

```sh
cp -R build/tmp/kwork/drivers/net/wireless/ath /tmp/ath
python3 tools/ath9k-426-debug/patch_dbghub.py /tmp/ath
python3 tools/ath9k-426-debug/patch_xtal.py /tmp/ath      # or patch_quiet.py
make -C build/tmp/kwork ARCH=mips CROSS_COMPILE=mips-linux-gnu- M=/tmp/ath/ath9k \
    CONFIG_ATH9K=m CONFIG_ATH9K_HW=m CONFIG_ATH9K_COMMON=m modules
```

Then copy `ath9k.ko` to the Hub and replace the running module until the next boot: `rmmod ath9k && insmod /tmp/ath9k.ko xtal_war=1`.
