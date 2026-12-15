# 12-Step Program licensing

The 12-Step Program **firmware** is free software under the GNU General Public License, version 3 only
(`GPL-3.0-only`, full text in `LICENSE`). If you distribute it, or firmware built from it, give your recipients its
complete corresponding source under the same licence.

| What | Licence | Where |
| --- | --- | --- |
| The sketch: `pocket-drums/` (sequencer, drum synthesis, spring, master stage, pads) | GPL-3.0-only | |
| From Bigorna and Tonitor (Nuno Zimas): the FM drum engine and fixed-point helpers, `pocket-drums/vendor/`, and the tables `make-tables.py` derives from Bigorna's recipes | GPL-3.0-only | <https://github.com/nzimas/bigorna> |
| The platform changes, `platform/open-smc-pad-pocket.patch` | MIT | `LICENSES/MIT.txt` |
| The browser installer's protocol code: `docs/js/pocketinstall.js` (a port of open-smc-pad-pocket's `host/install_from_stock.py`, `sinco_flash.py`, `jlimage.py`, `bootpkg.py`) and `docs/js/smcpad.js` (its web UI's DFU engine, as it is) | MIT | `LICENSES/MIT.txt` |
| The website, logo and documentation | MIT | `LICENSES/MIT.txt` |
| open-smc-pad-pocket: the platform the sketch links against, and the installer and bootloader images in `docs/firmware/` (`install.bin`, `boot_area.bin`, built from its `fw/boot/`) | MIT | <https://github.com/DRCRecoveryData/open-smc-pad-pocket> |
| JieLi SDK libraries linked into the firmware image by the platform build: the AC63 SDK (Apache-2.0) and, for Bluetooth audio, the AC696N SDK V1.7.0's Bluetooth stack, as open-smc-pad-pocket uses them. No SDK file is in this tree. | the SDKs' own terms | <https://github.com/Jieli-Tech/fw-AC63_BT_SDK> |

M-VAVE and SMC-PAD are names of their owners, used only to name the hardware the firmware runs on.
