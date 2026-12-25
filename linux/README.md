# Marvo KG-901 — native Linux GTK3 port

A native C/GTK3 utility for the Marvo KG-901 gaming keyboard. It replaces the Windows Shinetek driver UI with a GTK3 application, a hidapi backend, editable vendor-format profile files, and a keyboard map.

**Implemented:** HID discovery/connect/disconnect for VID:PID 1a2c:99f4, the vendor status transaction, a 22-effect Panel LED editor, opt-in LED feature-report writes, a 117-entry vendor key map, and an offline macro XML editor. The packet implementation is static reverse engineering and still needs validation on a physical keyboard.

## Original vendor XML corpus

The full recovered XML corpus from the nested vendor archive is preserved under `data/vendor-original/`, including the original operational files (`config.xml`, `ledeffect.xml`, `macro.xml`, `record.xml`, `sidemodel.xml`, `positions.xml`) and the original SOUI UI definitions. See [`docs/vendor-xml-format.md`](docs/vendor-xml-format.md) for field-by-field schema notes, multi-root document handling, macro assignment mapping, and confidence boundaries. Original files are preserved as fixtures; the Linux app must not silently rewrite or discard unknown vendor fields.

The `record.xml` file contains six assignments for Insert/Home/PageUp/Delete/End/PageDown, confirming the A1–A6 alternate macro layer. `sidemodel.xml` contains 12 per-effect brightness values on its own 0–7 range; the GTK editor now exposes the 12 original Side LED styles, but does not send an undocumented hardware command.

## Build (Debian / Ubuntu / Kubuntu)

```sh
sudo apt install build-essential pkg-config libgtk-3-dev libhidapi-dev libxml2-dev
make
make test
./marvo-kg901
```

Install the binary and udev rule:

```sh
sudo make install
sudo udevadm control --reload-rules
sudo udevadm trigger
```

Unplug and replug the keyboard after installing the rule. Run the application as the desktop user, not with sudo. The rule adds TAG+=uaccess to matching hidraw nodes.

## Reverse-engineering evidence

The repository's Keyboard_software.7z contains the ShinetekTools Windows utility, UI resources, XML profiles, and keyboard geometry. Archive SHA-256:

225d37bacafa9bb4a8fd1ae853297bfe3c87e4befa3d64c00ca339926a8b9324

The vendor executable is a 32-bit Windows PE importing HID.DLL and SETUPAPI.DLL, including HidD_GetFeature and HidD_SetFeature. config.xml identifies VID 1a2c, PID 99f4, interface 1, subdevice 7. It is HID feature-report I/O, not a serial interface.

Static disassembly established an 8-byte status transaction at 0x41d08c:

```text
07 F1 00 00 00 00 00 00
```

It is sent with HidD_SetFeature, followed by an 8-byte HidD_GetFeature operation.

The Panel LED routine at 0x41fa00 constructs report 07 FF. The reconstructed layout is:

| Byte | Meaning |
|---:|---|
| 0 | Report ID 0x07 |
| 1 | Panel LED command 0xFF |
| 2 | Vendor-mapped direction (1->0, 2->1, 3->2) |
| 3 | Effect index (0-21) |
| 4 | Speed (0-2) |
| 5 | Selection/custom flag (0-1) |
| 6 | Direction (same mapped value) |
| 7 | Brightness (0-5) |

This is cross-checked against the vendor's ledeffect.xml four-field records and explicit stores in the disassembly. It is not hardware-verified. LED writes are disabled by default and require an explicit experimental-write checkbox.

The original positions.xml contains 117 entries; 88 have visible hit rectangles with vendor key IDs and USB HID usages. The six A1–A6 labels are aliases for standard navigation keys, not additional physical keys. The XML `id` field is treated as a vendor key ID (not assumed to be a Windows VK), while `va` is preserved as the USB HID usage. The GTK3 keyboard page uses the exact 600×291 img_keboard_demo.png artwork (with normal/checked/floating variants also bundled) and overlays the corresponding vendor hit rectangles, so the real legends remain visible. The six right-side dual-purpose keys are identified with both labels: A1/Insert, A2/Home, A3/Page Up, A4/Delete, A5/End and A6/Page Down; the GTK selection readout reports both the normal function and macro-layer label. The 22 effect names and ordering are confirmed by the `dlg_main.xml` UI resource and the three scrolled segments in `dickhead_made_menu.jpg`. The 22-effect control-page dispatch table is recovered from PE address `0x41f538` and its jump table at `0x41f528`: effects 0–1 show Brightness only; 2–3 show Speed and Brightness; 4–7 show Speed, Brightness and Left/Right direction; 8–20 show Speed and Brightness; effect 21 shows Brightness and the M1/M2 loader (its Speed slider is hidden). `Startup Screen` (effect 20) therefore correctly shows just Speed and Brightness, as in the main screenshot. The vendor macro.xml has two top-level elements (config and macro); the loader wraps this malformed multi-root form before parsing.

## Lighting controls recovered from the original application

The Panel LED effect dropdown includes all 22 original names and uses the original per-effect control layouts. The Side LED editor separately includes all 12 original names from `dlg_main.xml`, with one brightness control using the vendor's 0–7 range and per-effect values from `sidemodel.xml`. Original names, defaults, and per-effect settings are preserved locally. Side LED hardware writes remain disabled because the command path has not been decoded.

## Current implementation boundary

The XML corpus now establishes more of the desktop data model than the first port pass handled. The current executable still does not expose a complete editor for `record.xml` assignments or the shortcut definitions in `config.xml`; these are documented and preserved, not falsely advertised as functional device controls. The Side LED profile editor is available, but its hardware command is not yet decoded. Macro recording and device upload are not implemented.

## Not yet implemented

Macro recording/upload, per-key RGB, hidden side-LED commands, P1/P2/P3 onboard profile switching, flash persistence, tray behavior and factory Restore are not enabled. The binary contains additional packet prefixes (including 07 F0 AA and a 07 FF ... FF 20 side path), but their full semantics have not been established. No guessed commands are emitted.

The macro editor is intentionally offline-only: it reads and writes vendor-shaped XML under ~/.config/marvo-kg901/, but does not claim to upload it to the keyboard.

## Layout

- src/ — GTK3 application, hidapi transport, XML profile handling and keyboard renderer.
- data/ — vendor-derived key geometry/configuration and default profiles.
- udev/ — per-device desktop-session access rule.
- Makefile — build, data validation, install and uninstall.

## Next reverse-engineering tasks

1. Capture the 07 F1 and 07 FF reports from a physical KG-901 and compare the response/LED behavior.
2. Trace the side-LED 07 FF ... FF 20 branch and map 07 F0 AA.
3. Trace the complete macro recording and upload routine.
4. Identify non-destructive profile switching/persistence before attempting flash or Restore operations.
