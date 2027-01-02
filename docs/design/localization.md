# Localization

[Architecture](../architecture.md#runtime-layers) · [Assets](asset.md#packages) · [Text](text.md) · [Game UI](ui.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`localization` resolves messages for UI, dialogue, subtitles and scripts. It is an L3 runtime module under `engine/code/runtime/localization/` with the namespace `wmoge::localization`. It depends on `core`, `di`, `asset` and `config`.

The module has no dependency on ECS, input, glyphs or rendering.

## Tables and messages

Engine, plugins and games can each supply multiple tables. Author one UTF-8 YAML `.wgloc` per table and language. Use language tags such as `en-US`, `de-DE` and `ja-JP`. Each translation asset has its own UUID. A strong `LocalizationId` wraps a `StringId` for the stable, qualified message key shared across translations.

```yaml
# assets/locale/en-US/hud.wgloc
type: wmoge.localization.StringTable
id: 5ec373d2-8c48-4322-a04e-429c54a45cb9
version: 1
data:
  table: hud
  language: en-US
  messages:
    - { key: hud.pickup, value: "Press {icon:gameplay.interact} to pick up {item}" }
    - { key: hud.ammo, value: "{icon:ammo} {current, number}/{capacity, number}" }
    - { key: hud.keys, value: "{count, plural, one {One key} other {# keys}}" }
```

Translators control word order, punctuation, icons, plurals and grammatical variants. Compile expressions offline into compact instructions and literal ranges. Validate duplicate keys, missing translations against the base language, argument names and types, valid branches and icon IDs. Distinguish intentional fallback from accidental omissions.

Use lightweight runtime formatting with cooked locale rules for numbers, dates and plural selection. ICU is a candidate for offline rule generation only. Keep ordinary engine diagnostics locale-independent. Game-supplied strings are literal text and cannot inject markup or instructions.

## Runtime API

```cpp
using wmoge::localization::LocalizationId;
using wmoge::localization::MessageArg;

const LocalizationId pickup{"hud.pickup"_sid};
const MessageArg args[] = {MessageArg::text("item"_sid, item_name)};
WG_TRY(localization.format(pickup, args, output));

const MessageArg ammo[] = {
    MessageArg::integer("current"_sid, current),
    MessageArg::integer("capacity"_sid, capacity),
};
WG_TRY(localization.format(LocalizationId{"hud.ammo"_sid}, ammo, output));
```

UI resolves action icons against current bindings and game icons against its icon set. Nonvisual consumers can supply text equivalents.

## Language packages

```mermaid
flowchart LR
    Language[Language and fallback chain] --> Packages[Selected packages]
    Packages --> Tables[Resident and streamed tables]
    Tables --> Format[Format with game arguments]
    Format --> Runs[Text and icon runs]
```

- Keep shared assets in the base package. Group translations, fonts, atlas pages and other language-specific data in separate `.wgpak` files. A shared font can live in the base package. Resolve logical table and font-family names by language through the [manifest](asset.md#cooked-data). Avoid hard dependencies from common assets to every language.
- Read the preferred language from player settings. With `de-DE` selected and `en-US` configured as fallback, mount `base.wgpak`, `de-DE.wgpak` and `en-US.wgpak`. Leave `ja-JP.wgpak` closed.
- [Voices](audio.md#dialogue) are in the package of their language. The player can choose another language for them, which is then mounted too. They have no fallback.
- Mount only the base, the selected languages and ordered fallbacks. Reject cycles. Keep common tables resident. The content owner requests dialogue and region tables asynchronously. Lookup never starts IO.

## Failures

| Problem | Result |
| --- | --- |
| Table still loading | Use the first resident fallback or return a pending status. Refresh the message when the table arrives |
| Key absent from the entire fallback chain | Return a missing-key error. Report the key in development |
| Argument mismatch or output overflow | Return an error without publishing a partial message |
| Language change fails | Keep the previous language and fonts |

## Memory and threading

Plain lookup borrows UTF-8 bytes from a retained table without allocating. The view expires on table replacement or release. Long-lived callers keep IDs and resolve them again. `format` writes text and symbolic icon runs into resettable caller buffers or scoped scratch.

Prepare replacement tables, font families and active streamed content asynchronously. Publish them together at a frame boundary, advance the locale revision and invalidate affected UI and layout caches. Release old packages after readers and frames retire.

## Delivery

| Step | Contents | Milestone |
| --- | --- | --- |
| 1 | Cook tables and locale rules, resolve keys and format messages | M10 |
| 2 | Stream tables and switch language packages ([#148](https://github.com/EgorOrachyov/wmoge/issues/148)) | M10 |

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Qualified keys across languages | One ID survives a language change. Cooking must catch duplicate keys | Asset UUIDs alone identify individual translations |
| Cook message instructions | Translators control word order and grammar. Changes require cooking | Parsing source expressions during gameplay adds work to each lookup |
| Separate language packages | Unused languages stay on disk. A switch temporarily retains both sets | One package simplifies mounting but couples all languages |
