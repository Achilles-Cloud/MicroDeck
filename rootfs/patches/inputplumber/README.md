# InputPlumber patches

Applied to InputPlumber v0.85.0 by its Arch package (`rootfs/alarm/pkgbuild/inputplumber`). 0003-0006 were written by [Producdevity](https://github.com/Producdevity) for
[DuoDeck](https://github.com/Producdevity/duodeck) (`packages/inputplumber`, GPL-3.0), which measured them on the RG DS (RK3568), and taken
unchanged apart from an `Author`/`Origin` header. DuoDeck's 0001/0002 (touchscreen as trackpads) are not needed on handhelds without a
touchscreen.

| Patch | Applies to | What |
| --- | --- | --- |
| `0003` | InputPlumber | After 1 s without input, gamepad/keyboard/touchscreen sources wait in `poll()` on the device (up to 16 ms) instead of reading it every 2.5 ms. |
| `0004` | InputPlumber | The Deck target takes all queued USB transfers per poll, leaves idle mouse/keyboard IN transfers unanswered (a real device NAKs them) and holds the controller transfer until its state changes or 16 ms pass. |
| `0005` | virtual-usb-rs | `take_unlinked()`: a held transfer the host cancelled (Steam closing the device) is dropped instead of answered, which vhci-hcd would treat as a connection error. |
| `0006` | virtual-usb-rs | OUT transfers are acknowledged with their real length, so a 65-byte HID feature report returns 65; SDL's Steam Deck driver drops the controller otherwise. |
| `0007` | InputPlumber | Ours. With `INPUTPLUMBER_GUIDE_DOUBLE_TAP_MS` set (`overlay/etc/systemd/system/inputplumber.service.d/`), the Guide button, the only menu button on the H700 handhelds, sends Quick Access on a double tap, Guide on a single tap (once the window has passed) and holds Guide when held or chorded. |

`0005` and `0006` patch the virtual-usb-rs revision locked in InputPlumber's `Cargo.lock`; the workflow appends a
`[patch]` section to `Cargo.toml` so Cargo builds the patched copy.

DuoDeck's numbers (idle, Steam at home): context switches 2753/s -> 865/s, InputPlumber CPU 5.9% -> 3.1% of a core,
button-to-Deck-report median 3.8 ms -> 0.7 ms. On the RG40XX-H: context switches 1533/s -> 614/s, CPU 1.9 % -> 1.2 % of a core, and
feature reports return 65 bytes instead of 0 (`docs/findings.md`, 2026-12-01).
