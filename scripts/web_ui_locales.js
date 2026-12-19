#!/usr/bin/env node
'use strict';

// Translation status of the Web UI catalogs, for people and for the gates.
// Everything comes from en.json, the files in the folder and Intl, so a new
// text or language never needs a change here. docs/TRANSLATING.md is the guide.

const fs = require('fs');
const path = require('path');
const {basisOf, defaultLocalesDir, loadEnglish, normalizeLanguageCode, pluralCategories,
  readJson, readLocales} = require('./localize_web_ui.js');

const USAGE = `Usage: ./scripts/dev locales [--detail [LANGUAGE] | --check | --sync LANGUAGE [--reviewed]]

  (no option)          one line per language with what is left to translate
  --detail [LANGUAGE]  the texts behind those counts, by section
  --check              fail on a file or a translation that cannot be used; gaps are fine
  --sync LANGUAGE      create the language's file, or bring it up to date with English:
                       new texts appear empty and removed ones go away
  --reviewed           with --sync: every translation present matches today's English`;

const LISTS = {
  missing: 'missing (shown in English)',
  outdated: 'outdated (the English text changed since; the translation is still used)',
  rejected: 'rejected (cannot be used; shown in English)',
  obsolete: 'obsolete (no longer in English; ignored)',
};

// Catalogs are other people's files: nothing in them may act on the terminal.
const printable = (value) => JSON.stringify(value).replace(/[\p{Cc}\p{Cf}]/gu, (char) =>
  `\\u${char.charCodeAt(0).toString(16).padStart(4, '0')}`);

function summary({english, others}) {
  const total = Object.keys(english.strings).length;
  return [`en: ${total} texts, the reference`, ...others.map((entry) => entry.unusable
    ? `${entry.tag}: cannot be used, left out of builds: ${entry.unusable}`
    : `${entry.tag} (${entry.catalog.language}): ${total - entry.missing.length - entry.rejected.length} ` +
      `of ${total} translated; ${Object.keys(LISTS).map((list) => `${entry[list].length} ${list}`).join(', ')}`)];
}

function detail({english, others}, tag) {
  if (tag && !others.some((entry) => entry.tag === tag)) {
    throw new Error(tag === 'en' ? 'English is the reference: it has no gaps'
      : `there is no ${tag}.json; create it with --sync ${tag}`);
  }
  return others.filter((entry) => !tag || entry.tag === tag).flatMap((entry) => {
    if (entry.unusable) return [`${entry.tag}: cannot be used: ${entry.unusable}`];
    const lines = [];
    for (const [list, title] of Object.entries(LISTS)) {
      if (!entry[list].length) continue;
      lines.push('', `${entry.tag}: ${entry[list].length} ${title}`);
      let section = '';
      for (const item of entry[list]) {
        const key = item.key || item;
        if (key.split('.')[0] !== section) lines.push(`  ${(section = key.split('.')[0])}`);
        const note = english.notes?.[key] ? `  (${english.notes[key]})` : '';
        lines.push(`    ${key}${list === 'obsolete' ? '' : `: ${printable(english.strings[key])}`}` +
          `${item.reason ? `  -> ${item.reason}` : ''}${note}`);
      }
    }
    return lines.length ? lines : [`${entry.tag}: complete`];
  });
}

// Rewrites a catalog in English key order. Only a text's presence is decided
// here: translations stay as written, also the ones that cannot be used yet.
function sync(tag, {localesDir = defaultLocalesDir, reviewed = false} = {}) {
  if (tag === 'en') throw new Error('en.json is the reference: edit it directly');
  const english = loadEnglish({localesDir});
  const file = path.join(localesDir, `${tag}.json`);
  const locale = new Intl.Locale(tag);
  const old = fs.existsSync(file) ? readJson(file) : {
    schemaVersion: 1, locale: tag,
    language: new Intl.DisplayNames([tag], {type: 'language'}).of(tag),
    direction: locale.getTextInfo().direction,
  };
  if (!old || typeof old !== 'object' || Array.isArray(old)) throw new Error(`${file} must hold one JSON object`);
  const own = (object, key) => object && typeof object === 'object' && Object.hasOwn(object, key)
    ? object[key] : undefined;
  const {strings, basis, ...head} = old;
  const next = {...head, strings: {}, basis: {}};
  const forms = pluralCategories(own(old.settings, 'intl') || tag);
  for (const [key, text] of Object.entries(english.strings)) {
    const translated = own(strings, key);
    next.strings[key] = translated ?? (typeof text === 'string' ? ''
      : Object.fromEntries(forms.map((form) => [form, ''])));
    const empty = [next.strings[key]].flatMap((value) =>
      value && typeof value === 'object' ? Object.values(value) : value).every((value) => value === '');
    if (!empty) next.basis[key] = (!reviewed && own(basis, key)) || basisOf(text);
  }
  fs.writeFileSync(file, `${JSON.stringify(next, null, 2)}\n`);
  return file;
}

// Two stand-in languages, made from English for tests and the design preview
// and never shipped: one a third longer with accented capitals and Cyrillic,
// one from right to left that changes every setting. Marks around each text
// show at a glance what is not translatable and what is cut.
const PSEUDO = {
  'en-xa': {language: 'Ŝţàñđ-ïñ Ёж', direction: 'ltr', settings: {intl: 'ru'},
    letters: ['AaCcDdEeIiNnOoSsUuYyZz', 'ÁáÇçĐđÉéÍíÑñÖöŞşÛûŸÿŽž'], filler: 'ёжик щука '},
  'ar-xb': {language: 'تجربة', direction: 'rtl',
    settings: {intl: 'ar', numbering: 'latn', hourCycle: 'h12', yearPattern: '{1}/{0}', unitSpace: '',
      match: ['he', 'fa'], letterSpacing: false, uppercase: false},
    letters: ['abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ',
      'ابجدهوزحطيكلمنسعفصقرشتثخذضابجدهوزحطيكلمنسعفصقرشتثخذض'], filler: 'سلام '},
};
function pseudoCatalog(tag, english = loadEnglish()) {
  const {letters: [from, to], filler, ...head} = PSEUDO[tag];
  const change = (text) => text.split('|').map((variant) => variant.trim()
    ? `⟦${variant.replace(/\{[\w-]+\}|\p{L}/gu, (part) => to[from.indexOf(part)] ?? part)} ` +
      `${filler.repeat(9).slice(0, Math.min(60, Math.ceil(variant.length / 3)))}⟧` : variant).join('|');
  return {schemaVersion: 1, locale: tag, ...head, strings: Object.fromEntries(
      Object.entries(english.strings).map(([key, text]) => [key, typeof text === 'string' ? change(text)
        : Object.fromEntries(pluralCategories(head.settings.intl).map((form) =>
          [form, change(text[form] ?? text.other)]))]))};
}

// A folder with English and both stand-in languages.
function writePseudoLocales(dir) {
  fs.mkdirSync(dir, {recursive: true});
  const english = loadEnglish();
  fs.writeFileSync(path.join(dir, 'en.json'), JSON.stringify(english));
  for (const tag of Object.keys(PSEUDO)) {
    fs.writeFileSync(path.join(dir, `${tag}.json`), JSON.stringify(pseudoCatalog(tag, english)));
  }
  return dir;
}

function main(argv) {
  const args = argv.filter((arg) => arg !== '--reviewed');
  const [mode, language, ...extra] = args;
  const reviewed = args.length < argv.length;
  if (extra.length || (mode && !['--detail', '--check', '--sync'].includes(mode)) ||
      (reviewed && mode !== '--sync') || (mode === '--sync') > !!language || (mode === '--check' && language)) {
    console.error(USAGE);
    return 2;
  }
  const tag = language && normalizeLanguageCode(language);
  if (mode === '--sync') {
    console.log(`Updated ${path.relative(process.cwd(), sync(tag, {reviewed}))}`);
  }
  const locales = readLocales();
  console.log((mode === '--detail' ? detail(locales, tag) : summary(locales)).join('\n').trim());
  const unusable = locales.others.filter((entry) => entry.unusable || entry.rejected.length);
  if (mode !== '--check' || !unusable.length) return 0;
  console.error(`Web UI locales: fix ${unusable.map((entry) => entry.tag).join(', ')}; ` +
    'see what with ./scripts/dev locales --detail');
  return 1;
}

module.exports = {PSEUDO, detail, pseudoCatalog, summary, sync, writePseudoLocales};

if (require.main === module) {
  try {
    process.exitCode = main(process.argv.slice(2));
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
}
