# Localization

[Architecture](../architecture.md#runtime-layers) · [Assets](asset.md#packages) · [Text](text.md) · [Game UI](ui.md)

The L3 `localization` module resolves messages for UI, dialogue, subtitles and scripts. It depends on `core`, `di`, `asset` and `config`. It knows nothing about ECS, glyphs, input or rendering. Examples sketch the proposed APIs.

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

Plain lookup borrows UTF-8 bytes from a retained table without allocating. `format` writes text and symbolic icon runs into resettable caller-provided buffers or scoped scratch. Report absent keys, mismatched arguments and capacity errors explicitly. Never publish partial messages. UI resolves action icons against current bindings and game icons against its icon set. Nonvisual consumers can supply text equivalents.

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
- Mount the base, selected language and explicitly ordered fallbacks only. Other packs stay on disk. Keep common tables resident and stream dialogue or region tables on demand. The content owner requests tables asynchronously. Lookup never starts IO. If a requested table is still loading, use the first resident fallback or return a pending status. Reserve missing-key errors for confirmed omissions. Refresh affected messages when the table becomes resident.
- On a language change, prepare the replacement tables, font families and active streamed content asynchronously. Publish them together at a frame boundary, advance the locale revision and invalidate affected UI and layout caches. On failure retain the previous language. Release old packages after outstanding readers and frames retire.
- Resolve missing entries through the configured chain, rejecting cycles. Report unresolved keys during development. A borrowed view expires on table replacement or release. Persistent consumers keep IDs and resolve again.
