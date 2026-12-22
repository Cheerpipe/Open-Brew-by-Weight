# Localization for developers

How Web UI texts, formats and layout reach every language, and what to do when
you add or change one. Translators start with [Translate the Web UI](TRANSLATING.md).

## The contract

- `src/web/locales/en.json` is the reference. Every text the Web UI shows comes
  from it, and it is always complete.
- A language is one more file there, named by its tag. Nothing else lists the
  languages: not the sources, the firmware, the scripts, the tests or the
  documentation. Adding one costs flash and nothing else.
- Adding, changing or removing an English text never requires touching another
  catalog. A gap shows English.
- No catalog but `en.json` can break a build or a page, whatever it contains.
- What other programs read stays in English: API `message`, logs, CSV and JSON
  exports, and what goes to Beanconqueror and Visualizer. The API's stable
  `error`, `reason` and `params` are what the Web UI translates.

## Add or change a text

1. Add a key to `en.json`, in alphabetical order, named `section.what_it_says`.
   Write the whole sentence, with `{0}`, `{1}`… where values go.
2. Use it where it shows:

   | Place | Write |
   | --- | --- |
   | HTML text, or a `title`, `placeholder`, `aria-label`, `alt` or `data-label` | `{{webui:section.key}}` |
   | A script, as text (`textContent`, `confirm`, an attribute) | `__WEBUI_TEXT__("section.key")` |
   | A script, inside a string of markup (`innerHTML`) | `__WEBUI_HTML__("section.key")`, which is escaped |

3. If a short text can be misread, such as a noun that could be a verb, add a
   line to `notes` in `en.json`. Notes are for translators and never ship.

Changing the meaning of a text? Use a new key, so old translations of the old
meaning don't show. For a small correction keep the key: translations are then
reported as outdated and still used.

Delete the key when nothing uses it.

### Write texts that can be translated

- **Never build a sentence from pieces**: no `"Could not " + action`, no text that
  starts or ends with a space. Word order differs between languages.
- **Never read a shown text back**: compare states, modes and dates, not their labels.
- **Don't reuse a key** for another meaning because the English happens to match.
- **Use plural forms** for anything counted, also when English needs only one:

  ```json
  "history.day_shots": { "one": "{0} shot", "other": "{0} shots" }
  ```

  ```js
  R.plural(__WEBUI_TEXT__("history.day_shots"), count)
  ```

- **Leave room.** A translation is often a third longer, and some scripts need
  more height. Let text wrap; don't fix widths or heights around it.

### Numbers, units, dates

Use the helpers of `src/web/js/runtime.js`, which follow the page's language:

| Need | Helper |
| --- | --- |
| Fill a text's `{0}`, `{1}`… | `sub(text, [values])` |
| A counted text | `plural(forms, count, ...more)` |
| A number, with fixed decimals if given | `num(value, places)`, `fixed(value, places)` |
| A number with its unit | `withUnit(num(value, 1), UNIT.g)` |
| The same as markup, with a small unit | `smallUnit(num(value, 1), UNIT.g)` |
| A percentage | `percent(value)` |
| A date or time | `formatDate(date, options)` |

`toFixed`, `toLocaleString` and literal units are for what is not shown: SVG
paths, CSS, `value` attributes, exports and requests.

### Names people type

Preset names can be in any script. They are stored in 23 bytes of UTF-8, so the
Web UI counts bytes, not characters, and sends them in NFC. In the firmware,
shorten text with `copyCString` or `utf8FittingBytes`, which never cut inside a
character. The controller's name and the names given to scales stay ASCII: the
first is a network name, and an older firmware reading another scale name after a
rollback would discard the remembered scales.

## Styles

Write logical properties: `margin-inline-start`, `inset-inline-end`,
`text-align: start`. They mirror by themselves in a right-to-left language. Use
`left` with `50%` and a centring transform, which needs no mirroring, and
multiply other horizontal moves by `var(--dir)`.

Charts, sliders, the log and numbers with units read from left to right
everywhere. A new chart container joins the list in `global.css`.

A catalog's `letterSpacing` and `uppercase` settings reach the stylesheet as
`data-tracking` and `data-caps` on the page. Never test for a language in CSS or
in a script: if a language needs something else, it is a [setting](#add-a-setting).

## Errors from the firmware

The firmware answers with a stable `reason` and `params`; the Web UI writes the
sentence. A new reason needs an `err.*` key, and a new field label used in a
validation message needs an entry in `errorParamLabels` of `runtime.js`. See the
[Integration API](INTEGRATION_API.md).

## Add a setting

A setting describes something about a language that is neither a text nor known
to `Intl`. Add it to `SETTINGS` in `scripts/localize_web_ui.js` with its rule, read
it from `locale` in `runtime.js`, keep it optional with a default that suits most
languages, and describe it in [Settings](TRANSLATING.md#settings) for translators.

## How it works

**Build.** `scripts/localize_web_ui.js` reads the folder and resolves each catalog
against English. `scripts/gen_web_ui.js` moves the texts of each script into one
list at its top and leaves positions in the code. English, or the first language
asked for when English is left out, is the list inside the assets. Every other
language becomes `/i18n/<tag>.core.js` (shell, Home, notifications),
`/i18n/<tag>.views.js` (the other views) and `/i18n/<tag>.webmanifest`, with the
same positions and every gap already filled. A new view or script joins without
any change here.

**Choice.** `js/launch.js` runs before the first paint. It takes the language saved
on the device or the best match of the browser's languages, by exact tag and then
by language and script, so a reader of Traditional Chinese is not given Simplified.
It loads that language's core file ahead of the app's modules. `runtime.js` then
sets `lang`, `dir` and the style attributes and fills the shell's texts while the
loading screen covers them.

**When something is missing.** A file that doesn't arrive is asked for once more; if
that fails too, the page is in English, complete and working. A saved language that
this firmware lacks stays saved, and the browser's languages decide meanwhile.

**Offline and notifications.** The service worker installs with the language in use
and no other, adds one a person switches to, and starts afresh with each update. It
writes notifications in the language in use.

How these files are cached, directly and through the companion, is in
[Web UI files and caching](ARCHITECTURE.md#web-ui-files-and-caching).

## What the checks catch

| Mistake | Where it fails |
| --- | --- |
| A key that `en.json` lacks, or that nothing uses | Build and Web contracts |
| An English text with no words, with spaces at its ends, or with broken or invisible control characters | Build and Web contracts |
| A text with `{0}` or `\|` in HTML, where nothing fills it | Build and Web contracts |
| Plain text put into markup without escaping, or `.replace("{0}", value)` | Web contracts |
| Words written directly in HTML, or a sentence in a script | Web contracts, which render every view in a stand-in language |
| A semicolon, a stiff phrase, an internal word or a sentence that is too long in `en.json` | Web contracts. See [Writing for people](UX_WRITING.md) |
| `margin-left`, `text-align: right` and similar | `./scripts/dev test lint` |
| A field label the firmware sends that the Web UI can't translate | Build |
| A catalog file that can't be read, or a translation that can't be used | `./scripts/dev locales --check`, part of `test web` and of the R2 and R3 gates |
| A language too large for the image | `./scripts/dev test budgets`: one limit for the core file and one for the views file |

A new language makes every image larger, so the size budgets report it. Accept the
growth like any other reviewed one; see
[Size budgets and parallel work](../VALIDATION.md#size-budgets-and-parallel-work).

No check can see a single English word in a script, a key reused for another
meaning, or a layout that is too tight. For those, look at the stand-in languages:

```sh
./scripts/dev preview --language en-xa
./scripts/dev preview --language ar-xb
```

`en-xa` is a third longer, with accented capitals and Cyrillic letters. `ar-xb` runs
from right to left and changes every setting. Both put `⟦ ⟧` around each text, so a
cut or untranslated one stands out. They are made from `en.json` and never ship.
