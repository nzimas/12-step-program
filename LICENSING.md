# 12-Step Program licensing

The 12-Step Program **firmware** is free software under the GNU General Public License, version 3 only
(`GPL-3.0-only`, full text in `LICENSE`). If you distribute it, or firmware built from it, give your recipients its
complete corresponding source under the same licence.

| What | Licence | Where |
| --- | --- | --- |
| The sketch: `pocket-drums/` (sequencer, drum synthesis, spring, master stage, pads) | GPL-3.0-only | |
| From Bigorna and Tonitor (Nuno Zimas): the FM drum engine and fixed-point helpers, `pocket-drums/vendor/`, and the tables `make-tables.py` derives from Bigorna's recipes | GPL-3.0-only | <https://github.com/nzimas/bigorna> |
| The AY-3-8912 DAC level table in `pocket-drums/make-zx-tables.py`, from ayumi (Peter Sovietov) | MIT | <https://github.com/true-grue/ayumi> |
| The 6581 filter cutoff points and envelope rate periods in `pocket-drums/make-sid-tables.py`, from reSID (Dag Lem) | GPL-2.0-or-later | <https://github.com/libsidplayfp/resid> |
| The platform changes, `platform/open-smc-pad-pocket.patch` | MIT | `LICENSES/MIT.txt` |
| The browser installer's protocol code: `docs/js/pocketinstall.js` (a port of open-smc-pad-pocket's `host/install_from_stock.py`, `sinco_flash.py`, `jlimage.py`, `bootpkg.py`) and `docs/js/smcpad.js` (its web UI's DFU engine, as it is) | MIT | `LICENSES/MIT.txt` |
| The website, logo and documentation | MIT | `LICENSES/MIT.txt` |
| open-smc-pad-pocket: the platform the sketch links against, and the installer and bootloader images in `docs/firmware/` (`install.bin`, `boot_area.bin`, built from its `fw/boot/`) | MIT | <https://github.com/DRCRecoveryData/open-smc-pad-pocket> |
| JieLi SDK libraries linked into the firmware image by the platform build: the AC63 SDK (Apache-2.0) and, for Bluetooth audio, the AC696N SDK V1.7.0's Bluetooth stack, as open-smc-pad-pocket uses them. No SDK file is in this tree. | the SDKs' own terms | <https://github.com/Jieli-Tech/fw-AC63_BT_SDK> |

The ZX engine (`pocket-drums/Zx.c`) contains no code from other AY emulators. It follows their documented behaviour, and one choice comes from Game_Music_Emu's `Ay_Apu` by Shay Green (LGPL-2.1-or-later, <https://github.com/libgme/game-music-emu>): a tone above the output's Nyquist sounds at part of its level instead of full level.

The SID engine (`pocket-drums/Sid.c`) contains no code from other SID emulators. It follows their documented behaviour; its signal-dependent 6581 cutoff follows SIDLite's (Leandro Nini, GPL-2.0-or-later, <https://github.com/libsidplayfp/libsidplayfp>). The research notes in `research/sid/` list the emulators studied, each with its licence and source.

M-VAVE and SMC-PAD are names of their owners, used only to name the hardware the firmware runs on.
