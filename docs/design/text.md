# Fonts and text

[Localization](localization.md) · [Game UI](ui.md) · [Assets](asset.md#asset-files) · [Rendering](render.md#game-ui)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`text` measures and lays out UTF-8 text for widgets, subtitles and world labels. It is an L3 runtime module under `engine/code/runtime/text/` with the namespace `wmoge::text`. It depends on `core`, `di`, `math` and `asset`.

The module has no ECS, UI, localization or GPU dependency. The [debug font](render.md#shader) remains self-contained.

## Font assets

Import TrueType `.ttf` sources only. A `.wgfont` records the source and settings for repeatable offline cooking.

```yaml
# assets/fonts/guide.wgfont
type: wmoge.text.Font
id: 9ea23f70-ce4c-42d7-8fa4-bd9bce2be3bb
version: 1
import:
  importer: wmoge.font
  source: sources/fonts/guide.ttf
  settings:
    family: guide
    languages: [en-US, de-DE]
    atlas: MSDF
    bitmap_sizes: [12, 16]
```

Use vendored FreeType 2 in the cooker for outlines, metrics and small fixed-size bitmap glyphs. Pack atlas pages with glyph bounds, baseline offsets and UVs. Retain the shaping tables required by HarfBuzz and keep glyph IDs consistent with the atlas.

For scalable and world-space text, a separate offline step converts outlines into multi-channel signed distance fields (MSDF). RGB channels encode distances to glyph edges. The pixel shader reconstructs coverage at the displayed size, preserving sharp corners as the camera moves. See [font dependencies](../dependencies.md#font-processing).

Build coverage from translations, shaping substitutions and declared ranges for dynamic strings such as player names. Include a replacement glyph. Validate coverage during cooking. Store fonts and pages in [shared or language packages](localization.md#language-packages). **All glyph rasterization, MSDF generation and atlas packing happen offline.** Runtime only loads cooked pages. It never rasterizes glyphs or builds or extends atlases.

## Layout

```mermaid
flowchart LR
    Runs[Styled text and icons] --> Direction[Bidi and script runs]
    Direction --> Shape[Font fallback and shaping]
    Shape --> Lines[Wrap and align]
    Lines --> Output[Bounds and positioned quads]
```

The text module owns Unicode bidirectional ordering and line breaking. Cook the required Unicode property tables offline. At runtime resolve paragraph direction before shaping and reorder each wrapped line for display. HarfBuzz shapes individual runs.

1. Accept plain text or rich runs with color, style, size, emphasis and inline icons. Trusted markup produces runs. Icons carry an ID, size and baseline and participate in wrapping like one indivisible character.
2. Resolve direction, including mixed RTL and LTR text, and segment by script and style. Choose from ordered font families for whole shaping clusters. Use HarfBuzz for shaping, including ligatures and combining marks.
3. Apply spacing, line breaks, wrapping, alignment and clipping. Respect cluster boundaries and reshape at line breaks where required. Measurement and drawing use the same positions and bounds.
4. Emit renderer-independent glyph and icon quads with atlas references, UVs, colors and clip regions. Consumers choose screen or world placement. The renderer owns uploads, batching and shader selection.

## Runtime API

```cpp
const text::LayoutDesc desc{
    .family = "guide"_sid,
    .size = 24.0f,
    .max_width = 480.0f,
    .alignment = text::Alignment::Center,
};
WG_TRY(text_system.layout(desc, runs, layout));
const auto bounds = layout.bounds();
WG_TRY(layout.emit_quads(quads));
```

## Failures

| Problem | Result |
| --- | --- |
| Missing required glyphs during cooking | Report the missing coverage before packaging |
| No font covers a runtime cluster | Use the replacement glyph. Warn once per missing case in development |
| Shaping or output buffer exhausted | Return a capacity error |
| Cache full and no entry can be evicted | Return the scratch result without caching it |

## Memory and threading

Keep HarfBuzz private to the runtime shaping adapter. Prepare fonts and preallocate reusable shaping buffers during font loading. Give each concurrent operation exclusive use of a buffer and reset it without freeing capacity. Use bounded caller outputs and scratch. Verify internal allocations under load before adopting the adapter. Shaping must never grow buffers or allocate on the heap in the frame loop.

Cache shaping by text, language, direction, script, style and font revision. Cache layout additionally by available space, scale, spacing and icon metrics. Give shaping and layout caches separate byte and entry limits. Evict least recently used unpinned entries.

Changing a world transform alone requires no reshaping. Retain font pages through GPU retirement. Do not retain borrowed string views or frame scratch in caches.

## Delivery

| Step | Contents | Milestone |
| --- | --- | --- |
| 1 | Cook TTF fonts, atlas pages and shaping data | M10 |
| 2 | Shape and lay out multilingual text and icons ([#149](https://github.com/EgorOrachyov/wmoge/issues/149)) | M10 |

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Cook all glyphs offline | Frame cost stays predictable. Dynamic strings need declared coverage | Runtime rasterization handles arbitrary glyphs but can stall a frame |
| Bitmap and MSDF atlases | Bitmaps suit small sizes. MSDF preserves corners as world text scales | Bitmaps alone need more sizes and atlas space |
| Shape runs at runtime with HarfBuzz | Handles dynamic values and mixed scripts. Requires bounded buffers | Precomputed runs only work for known strings |
| Separate shaping and layout caches | Resizing a widget can reuse shaped runs. Both caches need budgets | One cache is simpler but repeats shaping on resize |
