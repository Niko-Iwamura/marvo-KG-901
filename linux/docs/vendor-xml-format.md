# Original Shinetek KG-901 XML formats

This document records what is directly present in the recovered vendor files under `linux/data/vendor-original/`. It separates observed schema from protocol behavior that still requires tracing or hardware confirmation.

## Recovered corpus

The nested `Gaming Keyboard.7z` archive contains six operational/profile XML files and UI-resource XML files. The originals are preserved byte-for-byte (including original spelling and multi-root documents) in `linux/data/vendor-original/`; do not normalize or overwrite them. `INVENTORY.tsv` records source paths and sizes.

Primary files:

| Original file | Purpose established from content |
|---|---|
| `config.xml` | USB identity, language, media/function-key definitions and Windows shortcut sequences |
| `ledeffect.xml` | 22 per-effect Panel LED parameter records and selected-effect index |
| `macro.xml` | Macro editor options plus named macro groups and ordered key events |
| `record.xml` | Six recorded macro assignments associated with the six dual-purpose navigation keys |
| `sidemodel.xml` | Twelve side-light brightness entries |
| `positions.xml` | Vendor key IDs, USB usages, labels and hit rectangles |

UI definitions include `uires/xml/dlg_main.xml`, `uires/xml/macro.xml`, `uires/xml/page_*.xml`, tray/menu dialogs, and language/skin values. They are evidence for original control structure and labels, not hardware protocol documentation by themselves.

## Schema notes

### config.xml

The document is a sequence of top-level elements rather than one well-formed XML root:

- `local@language`: UI language (the recovered file says `en`).
- `usb@vid`, `pid`, `interface`, `subdevice`: `1a2c:99f4`, interface `1`, subdevice/collection `7`.
- `funkey/key`: Windows media/browser/system actions. Attributes include `name`, numeric `code`, optional `path`, and optional `argm`.
- `combkey/key`: named shortcut sequences. `code` is a comma-separated sequence; colon-separated suffixes encode delays (the XML comment gives examples). `info` is a human-readable shortcut label.

The Windows paths and shell actions are not portable. A Linux port must map only safe, well-defined actions to desktop portals/standard applications; it must never execute arbitrary paths from imported XML without explicit user review.

### ledeffect.xml

Root `effect` has `sel` (selected effect index). It contains 22 ordered `item` elements, corresponding to effect indices 0–21 in the vendor UI. Each item has:

- `speed`: observed UI range 0–2.
- `brightness`: observed UI range 0–5.
- `deriction`: vendor's misspelled attribute; preserve this exact spelling for compatibility.
- `selection`: 0/1 flag.

The UI definition in `dlg_main.xml` declares different control layouts across four effect pages: page templates include speed+brightness+direction, speed+brightness, brightness-only, and brightness plus M1/M2 loader controls. Do not assume every effect meaningfully uses every field just because the XML stores four attributes. The exact effect-to-page binding must be established from the executable's event handlers before presenting unsupported controls as active.

### macro.xml

The original is deliberately multi-root: a `config` element followed by a `macro` element. It is not a well-formed single-root XML document. A tolerant reader can wrap the sequence in a synthetic root, but a writer intended for the Windows application must continue to emit the original two-root shape.

Observed `config` attributes: `type`, `repeat`, `mode`, `delay`, `media`, `function`, `group`, `skcode`. The UI labels show three delay modes: Record Delay, Fixed Delay, and No Delay. The `macro` element contains `group name` elements; each group contains ordered `item` events with `code`, `state`, `delay`, and `name`.

The UI table explicitly labels these fields Code, Name, State and Delay/ms. Preserve order and values; press/release state is represented as 0/1 in the sample. The UI also supports group add/delete, event reorder/delete/clear, repeat count, delay amount, and starting/stopping recording.

### record.xml

This is another multi-root sequence: six sibling `record` elements. Each record has `code`, `type`, `repeat`, `name`, and `group`, followed by ordered `item` events (`code`, `state`, `delay`, optional `name`).

The six assignment codes are 301, 292, 289, 302, 291 and 290. These correspond to Insert, Home, PageUp, Del, End and PageDown — the same physical navigation keys shown with A1–A6 alternate labels on the keyboard. This confirms A1–A6 are alternate macro-layer assignments, not six extra physical keys. The sample records contain Windows virtual-key sequences for shortcuts such as Win+M, Win+D, Ctrl+X/C/V, and an Alt+Space+X sequence.

A Linux editor should expose the assignment target separately from the event list. The event codes are vendor/Windows-oriented values; they must not be blindly replayed as Linux keycodes. A safe Linux implementation should translate through an explicit, reviewed mapping and retain unknown codes losslessly.

### sidemodel.xml

Root `effect` has `sel` and 12 ordered `item` elements, each with a `brightness` attribute. The recovered values include 4 and 7. This is a different scale from the Panel LED slider's 0–5 range. Preserve the observed 12-channel model and do not clamp it to the Panel LED range. The meaning/order of the 12 channels and the device command used to apply them remain to be established.

### positions.xml

Contains 117 `pos` records, of which 88 have non-zero visible rectangles in the recovered map. Attributes include `rect`, vendor `id`, USB usage `va`, `name`, and (in the Linux-annotated copy) alternate label `alt`. Do not reinterpret vendor `id` as a Windows virtual-key code. A1–A6 aliases are paired with Insert, Home, PageUp, Delete, End and PageDown respectively.

## Implementation implications

1. Keep original vendor XML unchanged as test fixtures and provenance.
2. Parse/write the vendor multi-root formats without silently dropping unknown attributes or records.
3. Preserve the 22 effect rows, selected-effect index, exact attribute spelling and distinct control-page semantics.
4. Implement the six `record` assignments as a separate editable model, not as ordinary `macro` groups.
5. Implement the 12 side-light values as a separate model with their own range.
6. Treat config shortcut definitions as data, not commands to execute.
7. Do not send undocumented HID commands based only on XML names or UI labels.

## Confidence boundary

XML establishes the data model and parts of the Windows UI. It does not prove which HID report uploads each structure, how profile slots are committed to device flash, or what undocumented side-light/restore commands do. Those behaviors require tracing the corresponding executable call paths and, for final verification, observing a physical KG-901. The Linux app must report these distinctions rather than presenting local XML save as successful device upload.
