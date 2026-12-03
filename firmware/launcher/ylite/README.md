# Y-lite bootloader hook (opt-in)

`ylite/bootloader_components/ab_exit` is the #8 "universal PWR exit" hook (`docs/REVIEW-Y-lite-bootloader.md`, `docs/QEMU-X9-RESULTS.md`).
ESP-IDF links every component found in `<project>/bootloader_components/` into the 2nd stage bootloader, so the hook is kept **outside** that folder:
a plain `idf.py build` of the launcher produces the plain bootloader. To build the Y-lite bootloader on purpose:

```sh
cd firmware/launcher
cp -R ylite/bootloader_components bootloader_components      # opt in (the copy is git-ignored)
idf.py -DAB_ENABLE_ASSISTANT=1 -DAB_BOOT_YLITE=1 build        # launcher that arms the token + bootloader with the hook
rm -rf bootloader_components                                   # opt out again
```
Never flash the Y-lite bootloader without Ignacio's explicit OK for 0x0, a read-only `espefuse summary` and a 0x0 backup.
