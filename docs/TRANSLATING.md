# Translate the Web UI

The Web UI can speak any language. Each one is a single file, and you don't need
to finish it before it is useful: whatever you haven't translated yet simply
appears in English.

English is the only language included today. This guide shows how to add yours
and how to keep it up to date.

## Start your language

Translations live in `src/web/locales/`. The file is named after the language,
in lowercase: `es.json` for Spanish, `pt-br.json` for Brazilian Portuguese,
`zh-hans.json` for Simplified Chinese.

With the [developer tools](BUILD.md) installed, let the project create the file:

```sh
./scripts/dev locales --sync es
```

It contains every English text with an empty space for yours. Without the tools,
copy `en.json` under the new name, delete its `notes`, change the first lines as
described below, and replace the texts you want to translate.

The first lines describe the language:

| Line | Write |
| --- | --- |
| `locale` | The same code as the file name |
| `language` | The language's name as its speakers write it, such as `Español`. It is what people see when they choose it |
| `direction` | `ltr`, or `rtl` for languages written from right to left |
| `settings` | Optional. How the language writes dates, units and titles; see [Settings](#settings) |

## Translate

Each line has a name on the left, which never changes, and the text on the right:

```json
"shell.history": "Historial",
"runtime.day_at": "{0} a las {1}",
```

- **Find the English text** next to each name in `en.json`. Its `notes` section
  explains the words that are easy to misread: a *shot* is an espresso, not a
  photo.
- **Keep everything in braces**, such as `{0}` or `{machine}`. The Web UI puts a
  number, a name or a time there. Move them wherever your sentence needs them.
- **Keep the `|` signs.** They separate answers for different situations, always
  in the same order: `Yes|No`.
- **Leave names alone**: Open Brew by Weight, Beanconqueror, La Marzocco.
- **Keep tab names and figure labels short.** They share one line on a phone.
- **Write quotation marks inside a text as `\"`**, and a new line as `\n`.
- **Leave a text empty** (`""`) when you are not sure. English is better than a
  guess, above all in warnings about the machine, updates and resets.

### Numbers that change the sentence

Some texts have several forms, because "1 shot" and "2 shots" are written
differently. Give every form your language uses; the file created for you
already lists them:

```json
"history.day_shots": {
  "one": "{0} café",
  "many": "{0} cafés",
  "other": "{0} cafés"
},
```

`other` is always needed, and it stands in for any form you leave empty. In a
form used for a single number you may write the number as a word.

## Settings

Dates, month names, decimal commas and plural rules already follow the
language. `settings` is for the rest, and every line is optional:

| Setting | What it changes | Without it |
| --- | --- | --- |
| `hourCycle` | `h23` for 18:30, `h12` for 6:30 PM | What is usual in the language |
| `yearPattern` | Where the year goes in a date: `{0}` is the day and month, `{1}` the year | What is usual in the language |
| `unitSpace` | What separates a number from its unit: `" "` for 36 g, `""` for 36g | One space |
| `numbering` | The digits, by their standard short name, such as `arab` or `deva` | `latn`: 0 to 9 |
| `match` | Other languages that should get this one, such as `["nb", "nn"]` in `no.json`. One with a file of its own always gets that file | Only the file's own language |
| `letterSpacing` | `false` removes the extra space between letters of small titles, for scripts whose letters join | Kept |
| `uppercase` | `false` stops small titles from being written in capitals | Capitals |
| `intl` | The language whose rules for dates, numbers and plurals apply, if yours is too rare for browsers to know | The file's own language |

## See it

The preview shows your file on this computer, finished or not, without a
controller:

```sh
./scripts/dev preview --language es
```

Open the address it prints. To try it on your controller, build the firmware as
usual: every language in the folder is included. `--webui-language en,es`
includes only the ones you name; see [Build](BUILD.md#web-ui-language).

With more than one language in the firmware, each phone or computer follows its
own language, and **Settings → This device → Language** changes it.

## Check what is left

```sh
./scripts/dev locales
```

prints one line per language, and `./scripts/dev locales --detail es` lists the
texts behind each count:

| Count | Meaning |
| --- | --- |
| **missing** | Not translated yet. People see English |
| **outdated** | The English text changed after you translated it. People still see yours; read it again |
| **rejected** | It can't be used as it is, for example because `{0}` is gone. People see English, and the list says what to fix |
| **obsolete** | The Web UI no longer uses this text |

None of them stops anybody from building the firmware. Only a file that can't be
read at all, such as one with a missing comma, is left out, and the build says so.

## Keep it up to date

When the English texts have changed, run `--sync` again. It adds the new texts,
empty, removes the ones that are gone and leaves your translations alone:

```sh
./scripts/dev locales --sync es
```

After reading the outdated texts and correcting what needs it, tell the project
that everything matches today's English:

```sh
./scripts/dev locales --sync es --reviewed
```

## What stays in English

The log, exported files, names you can give to the controller and to scales, and
what other programs read are the same in every language. The Companion's own
pages and the Home Assistant integration have their own texts in
[their](https://github.com/Cheerpipe/open-brew-by-weight-companion)
[repositories](https://github.com/Cheerpipe/ha-open-brew-by-weight).

## Send it

Open a pull request with your file. If you made it without the tools, say so and
the rest can be completed for you. A second person who speaks the language should
read the warnings and the texts about updates and resets before it is published.
