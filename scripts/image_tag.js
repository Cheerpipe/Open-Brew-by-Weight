#!/usr/bin/env node
'use strict';

// Reads a compiled ESP32-S3 application image and reports the Open Brew by
// Weight identity the controller will look for during an OTA verify.
//
//   node scripts/image_tag.js <image.bin> [--expect-arch n16r8] [--json]
//
// A -full.bin is the whole flash for USB, so it's refused unless --extract FILE
// asks for the application in it. FILE stays empty for any other image.
//
// Exits non-zero when the file is not a usable Open Brew by Weight image, so
// the build can fail loudly rather than shipping a binary the controller would
// reject.

const fs = require('fs');
const crypto = require('crypto');

// Must stay in sync with FW_IMAGE_TAG_STRING (scripts/gen_version.sh) and the
// parser in src/OpenBrewByWeightOta.cpp.
const TAG_PREFIX = 'OPENBREWBYWEIGHT_FW_TAG_V2|';
const TAG_TERMINATOR = '|END';
const TAG_BODY_MAX_BYTES = 256;

const ESP_IMAGE_MAGIC = 0xe9;
const ESP_CHIP_ID_ESP32S3 = 0x0009;
const APP_DESC_OFFSET = 32;
const APP_DESC_MAGIC = 0xabcd5432;
const APP_DESC_PROJECT_NAME_OFFSET = APP_DESC_OFFSET + 48;
const APP_DESC_ELF_SHA256_OFFSET = APP_DESC_OFFSET + 144;
// esp_image_header_t.hash_appended: when set, the last 32 bytes are the
// SHA-256 of everything before them. This is the same digest the controller
// recomputes in esp_ota_end(), so checking it here catches a truncated or
// corrupted artifact before megabytes go over the air.
const IMAGE_HASH_APPENDED_OFFSET = 23;
const IMAGE_HASH_BYTES = 32;
// CMake project(openbrewbyweight) of `./scripts/dev build`; the tag below
// identifies the board, profiles and version.
const EXPECTED_PROJECT_NAME = 'openbrewbyweight';

function readCString(buffer, offset, capacity) {
  const end = Math.min(offset + capacity, buffer.length);
  let stop = end;
  for (let i = offset; i < end; i += 1) {
    if (buffer[i] === 0) {
      stop = i;
      break;
    }
  }
  return buffer.toString('latin1', offset, stop);
}

function parseTagBody(body) {
  if (body.includes('\0')) return null;
  const fields = {arch: '', hw: '', machine: '', ver: '', packed: ''};
  const seen = new Set();
  for (const part of body.split('|')) {
    const eq = part.indexOf('=');
    if (eq <= 0) continue;
    const key = part.slice(0, eq);
    if (Object.prototype.hasOwnProperty.call(fields, key)) {
      if (seen.has(key)) return null;
      seen.add(key);
      const value = part.slice(eq + 1);
      if ((key === 'arch' &&
           (!/^[a-z0-9]{1,15}$/.test(value) || value === 'unknown')) ||
          ((key === 'hw' || key === 'machine') &&
           !/^[a-z0-9][a-z0-9-]{0,62}$/.test(value)) ||
          (key === 'ver' && !/^[A-Za-z0-9.+_-]{1,47}$/.test(value)) ||
          (key === 'packed' && !/^\d{1,10}$/.test(value))) {
        return null;
      }
      fields[key] = value;
    }
  }
  if (!/^[a-z0-9]{1,15}$/.test(fields.arch) || fields.arch === 'unknown' ||
      !/^[a-z0-9][a-z0-9-]{0,62}$/.test(fields.hw) ||
      !/^[a-z0-9][a-z0-9-]{0,62}$/.test(fields.machine) ||
      !/^[A-Za-z0-9.+_-]{1,47}$/.test(fields.ver) ||
      !/^\d{1,10}$/.test(fields.packed)) {
    return null;
  }
  const packed = Number(fields.packed);
  if (!Number.isInteger(packed) || packed < 0 || packed > 0xffffffff) {
    return null;
  }
  return fields;
}

// Scans every occurrence rather than stopping at the first one: an image also
// contains the literals its own OTA code compares against.
function findImageTag(buffer) {
  const needle = Buffer.from(TAG_PREFIX, 'latin1');
  let from = 0;
  for (;;) {
    const at = buffer.indexOf(needle, from);
    if (at < 0) return null;
    from = at + 1;
    const bodyStart = at + needle.length;
    const window = buffer.toString(
        'latin1', bodyStart,
        Math.min(bodyStart + TAG_BODY_MAX_BYTES, buffer.length));
    const stop = window.indexOf(TAG_TERMINATOR);
    if (stop <= 0 || stop + TAG_TERMINATOR.length > TAG_BODY_MAX_BYTES) continue;
    const parsed = parseTagBody(window.slice(0, stop));
    if (parsed !== null) return {...parsed, tagOffset: at};
  }
}

// The application inside a whole flash image, which its own partition table finds.
// Null for any other file. The Web UI does the same in src/web/js/ota-image.js.
function fullImageApp(file) {
  if (file.length < 0x8020 || file[0] !== ESP_IMAGE_MAGIC ||
      file.readUInt32LE(APP_DESC_OFFSET) === APP_DESC_MAGIC) return null;
  for (let at = 0x8000; at + 32 <= file.length && file.readUInt16LE(at) === 0x50aa; at += 32) {
    // Type 0 is an app and subtype 0x10 the first OTA slot.
    if (file[at + 2] === 0 && file[at + 3] === 0x10) {
      const start = file.readUInt32LE(at + 4);
      return file.subarray(start, start + file.readUInt32LE(at + 8));
    }
  }
  return null;
}

function inspectImage(filePath) {
  const file = fs.readFileSync(filePath);
  const fullApp = fullImageApp(file);
  const buffer = fullApp || file;
  const problems = [];
  if (buffer.length < APP_DESC_OFFSET + 256) {
    problems.push('file is too short to be an application image');
    return {problems, buffer};
  }
  if (buffer[0] !== ESP_IMAGE_MAGIC) {
    problems.push(`missing ESP image magic 0xE9 (byte 0 = 0x${
        buffer[0].toString(16)})`);
  }
  const chipId = buffer.readUInt16LE(12);
  if (chipId !== ESP_CHIP_ID_ESP32S3) {
    problems.push(`wrong chip: 0x${chipId.toString(16).padStart(4, '0')} (expected ESP32-S3 0x0009)`);
  }
  const descMagic = buffer.readUInt32LE(APP_DESC_OFFSET);
  if (descMagic !== APP_DESC_MAGIC) {
    problems.push('application descriptor does not have the expected magic');
  }
  const projectName =
      readCString(buffer, APP_DESC_PROJECT_NAME_OFFSET, 32);
  if (projectName !== EXPECTED_PROJECT_NAME) {
    problems.push(`unexpected project_name: '${projectName}'`);
  }
  if (buffer[IMAGE_HASH_APPENDED_OFFSET] !== 1) {
    problems.push(
        'image has no trailing SHA-256, so completeness cannot be checked');
  } else {
    const body = buffer.subarray(0, buffer.length - IMAGE_HASH_BYTES);
    const expected = buffer.subarray(buffer.length - IMAGE_HASH_BYTES);
    const actual = crypto.createHash('sha256').update(body).digest();
    if (!actual.equals(expected)) {
      problems.push(
          'trailing SHA-256 mismatch: image is truncated or corrupt');
    }
  }
  const tag = findImageTag(buffer);
  if (tag === null) {
    problems.push(
        `marker ${TAG_PREFIX}… not found (built without scripts/dev build?)`);
  }
  return {problems, tag, fullApp, sizeBytes: buffer.length, projectName,
    elfSha256: buffer.subarray(APP_DESC_ELF_SHA256_OFFSET,
        APP_DESC_ELF_SHA256_OFFSET + 32).toString('hex'),
    imageSha256: buffer.subarray(buffer.length - IMAGE_HASH_BYTES).toString('hex')};
}

function main(argv) {
  let filePath = '';
  let expectArch = '';
  let expectHardware = '';
  let expectMachine = '';
  let extract = '';
  let asJson = false;
  for (let i = 0; i < argv.length; i += 1) {
    const arg = argv[i];
    if (arg === '--json') {
      asJson = true;
    } else if (arg === '--extract') {
      extract = argv[i + 1] || '';
      i += 1;
    } else if (arg === '--expect-arch') {
      expectArch = argv[i + 1] || '';
      i += 1;
    } else if (arg.startsWith('--expect-arch=')) {
      expectArch = arg.slice('--expect-arch='.length);
    } else if (arg === '--expect-hardware') {
      expectHardware = argv[i + 1] || '';
      i += 1;
    } else if (arg.startsWith('--expect-hardware=')) {
      expectHardware = arg.slice('--expect-hardware='.length);
    } else if (arg === '--expect-machine') {
      expectMachine = argv[i + 1] || '';
      i += 1;
    } else if (arg.startsWith('--expect-machine=')) {
      expectMachine = arg.slice('--expect-machine='.length);
    } else if (!filePath) {
      filePath = arg;
    } else {
      process.stderr.write(`Unexpected argument: ${arg}\n`);
      return 2;
    }
  }
  if (!filePath) {
    process.stderr.write(
        'Usage: node scripts/image_tag.js <image.bin> [--expect-arch <arch>] [--json]\n');
    return 2;
  }
  if (!fs.existsSync(filePath)) {
    process.stderr.write(`${filePath} does not exist\n`);
    return 1;
  }

  const result = inspectImage(filePath);
  if (result.fullApp && !extract) {
    result.problems.unshift(
        'this file has the whole flash for USB: use the one that ends in -ota.bin');
  }
  if (expectArch && result.tag && result.tag.arch !== expectArch) {
    result.problems.push(
        `image declares arch=${result.tag.arch} but expected ${expectArch}`);
  }
  // The name before its "-r<revision>" is the board or the machine itself.
  const named = (name) => name.replace(/-r\d+$/, '');
  for (const [what, actual, expected] of [['board', result.tag?.hw, expectHardware],
    ['machine', result.tag?.machine, expectMachine]]) {
    if (!actual || !expected || actual === expected) continue;
    result.problems.push(named(actual) === named(expected) ?
        `right ${what}, another compatibility revision: ${actual} (expected ${expected})` :
        `this image is for another ${what}: ${actual} (expected ${expected})`);
  }

  if (result.problems.length > 0) {
    process.stderr.write(`Invalid image: ${filePath}\n`);
    for (const problem of result.problems) {
      process.stderr.write(`  - ${problem}\n`);
    }
    return 1;
  }

  if (result.fullApp) fs.writeFileSync(extract, result.fullApp);
  if (asJson) {
    process.stdout.write(JSON.stringify({
      arch: result.tag.arch,
      hardware: result.tag.hw,
      machine: result.tag.machine,
      version: result.tag.ver,
      packed: Number(result.tag.packed),
      sizeBytes: result.sizeBytes,
      tagOffset: result.tag.tagOffset,
      projectName: result.projectName,
      elfSha256: result.elfSha256,
      imageSha256: result.imageSha256,
      formatVersion: 2,
    }) + '\n');
  } else {
    process.stdout.write(
        `arch=${result.tag.arch} hardware=${result.tag.hw} ` +
        `machine=${result.tag.machine} version=${result.tag.ver} ` +
        `packed=${result.tag.packed} size=${result.sizeBytes} ` +
        `tagOffset=${result.tag.tagOffset}\n`);
  }
  return 0;
}

if (require.main === module) {
  process.exit(main(process.argv.slice(2)));
}

module.exports = {findImageTag, fullImageApp, inspectImage};
