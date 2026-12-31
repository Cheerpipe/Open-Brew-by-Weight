#!/usr/bin/env bash
# Exercises retry/reconciliation policy without a controller or curl.
set -euo pipefail

repo_root="$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd)"
# shellcheck source=scripts/openbrewbyweight_ota.sh
source "$repo_root/scripts/openbrewbyweight_ota.sh"

body_file="$(mktemp "${TMPDIR:-/tmp}/openbrewbyweight-ota-cli-test.XXXXXX")"
image_file="$(mktemp "${TMPDIR:-/tmp}/openbrewbyweight-ota-cli-image.XXXXXX")"
chunk_file="$(mktemp "${TMPDIR:-/tmp}/openbrewbyweight-ota-cli-chunk.XXXXXX")"
session_file="$(mktemp "${TMPDIR:-/tmp}/openbrewbyweight-ota-cli-session.XXXXXX")"
output_file="$(mktemp "${TMPDIR:-/tmp}/openbrewbyweight-ota-cli-output.XXXXXX")"
trap 'rm -f "$body_file" "$image_file" "$chunk_file" "$session_file" "$output_file"' EXIT
node -e 'require("fs").writeFileSync(process.argv[1],Buffer.alloc(8192,90))' "$image_file"
OBBW_OTA_BODY_FILE="$body_file"
OBBW_OTA_SESSION_BODY="$session_file"
OBBW_OTA_CHUNK_FILE="$chunk_file"
OBBW_OTA_IMAGE_ARCH=n16r8
OBBW_OTA_IMAGE_HARDWARE=legacy
OBBW_OTA_IMAGE_MACHINE=legacy
OBBW_OTA_IMAGE_VERSION=1.2.3
OBBW_OTA_IMAGE_PACKED=16908291
OBBW_OTA_IMAGE="$image_file"
OBBW_OTA_IMAGE_SIZE=8192
OBBW_OTA_IMAGE_SHA256="$(shasum -a 256 "$image_file" | awk '{print $1}')"
OBBW_OTA_TRANSFER_ID=0123456789abcdef0123456789abcdef0123
OBBW_OTA_CHUNK_BYTES=4096
OBBW_OTA_RANGE_ATTEMPTS=3
OBBW_OTA_COMMIT_ATTEMPTS=3

failures=0
check() {
  if ! "$@"; then
    echo "FAIL: $*" >&2
    failures=$((failures + 1))
  fi
}

mock_mode=""
mock_patches=0
mock_offset=0
obbw_ota_request() {
  local method="$1" path="$2"
  if [[ "$method" == "POST" && "$path" == "/api/v1/ota/session" ]]; then
    if [[ "$mock_mode" == "session-refused" ]]; then
      printf '{"error":"OTA_SESSION_CONFLICT","message":"A different image owns the slot."}' > "$OBBW_OTA_BODY_FILE"
      OBBW_OTA_CURL_EXIT=0; OBBW_OTA_HTTP_STATUS=409; return 0
    fi
    local response_transfer="$OBBW_OTA_TRANSFER_ID"
    if [[ "$mock_mode" == "wrong-transfer" ]]; then
      response_transfer=another-transfer
    fi
    printf '{"otaProtocolVersion":3,"state":"receiving","transferId":"%s","sha256":"%s","expectedBytes":8192,"sessionArch":"n16r8","sessionHardware":"legacy","sessionMachine":"legacy","sessionVersion":"1.2.3","nextOffset":%s,"chunkBytes":4096}' "$response_transfer" "$OBBW_OTA_IMAGE_SHA256" "$mock_offset" > "$OBBW_OTA_BODY_FILE"
    OBBW_OTA_CURL_EXIT=0; OBBW_OTA_HTTP_STATUS=200; return 0
  fi
  if [[ "$method" == "PATCH" && "$path" == "/api/v1/ota" ]]; then
    mock_patches=$((mock_patches + 1))
    local header sent_offset=""
    for header in "$@"; do case "$header" in 'X-OTA-Offset: '*) sent_offset="${header#X-OTA-Offset: }";; esac; done
    mock_ranges="${mock_ranges:-}${sent_offset},"
    if [[ "$mock_mode" == "rewind" && "$mock_patches" == "2" ]]; then
      mock_offset=0
      printf '{}' > "$OBBW_OTA_BODY_FILE"
      OBBW_OTA_CURL_EXIT=56; OBBW_OTA_HTTP_STATUS=000; return 1
    fi
    if [[ "$mock_mode" == "stalled" || "$mock_mode" == "changed" ]]; then
      printf '{}' > "$OBBW_OTA_BODY_FILE"
      OBBW_OTA_CURL_EXIT=56; OBBW_OTA_HTTP_STATUS=000; return 1
    fi
    if [[ "$mock_mode" == "image-rewritten" ]]; then
      printf 'corrupted' > "$OBBW_OTA_IMAGE"
    fi
    if [[ "$mock_mode" == "retry" && "$mock_patches" == "1" ]]; then
      mock_offset=4096
      printf '{}' > "$OBBW_OTA_BODY_FILE"
      OBBW_OTA_CURL_EXIT=56
      OBBW_OTA_HTTP_STATUS=000
      return 1
    fi
    if [[ "$mock_mode" == "safety" ]]; then
      printf '{"error":"SAFETY_LOST"}' > "$OBBW_OTA_BODY_FILE"
      OBBW_OTA_CURL_EXIT=0
      OBBW_OTA_HTTP_STATUS=409
      return 0
    fi
    if [[ "$mock_mode" == "invalid-patch-offset" ]]; then
      printf '{"state":"receiving","transferId":"%s","sha256":"%s","nextOffset":8193}' "$OBBW_OTA_TRANSFER_ID" "$OBBW_OTA_IMAGE_SHA256" > "$OBBW_OTA_BODY_FILE"
      OBBW_OTA_CURL_EXIT=0
      OBBW_OTA_HTTP_STATUS=200
      return 0
    fi
    mock_offset=$((mock_offset + 4096))
    if (( mock_offset >= 8192 )); then
      printf '{"state":"staged","transferId":"%s","sha256":"%s","expectedBytes":8192,"otaProtocolVersion":3,"sessionArch":"n16r8","sessionHardware":"legacy","sessionMachine":"legacy","sessionVersion":"1.2.3","nextOffset":8192,"staged":{"arch":"n16r8","hardware":"legacy","machine":"legacy","version":"1.2.3","packed":16908291}}' "$OBBW_OTA_TRANSFER_ID" "$OBBW_OTA_IMAGE_SHA256" > "$OBBW_OTA_BODY_FILE"
    else
      printf '{"state":"receiving","transferId":"%s","sha256":"%s","expectedBytes":8192,"otaProtocolVersion":3,"sessionArch":"n16r8","sessionHardware":"legacy","sessionMachine":"legacy","sessionVersion":"1.2.3","nextOffset":%s}' "$OBBW_OTA_TRANSFER_ID" "$OBBW_OTA_IMAGE_SHA256" "$mock_offset" > "$OBBW_OTA_BODY_FILE"
    fi
    OBBW_OTA_CURL_EXIT=0
    OBBW_OTA_HTTP_STATUS=200
    return 0
  fi
  if [[ "$method" == "POST" && "$path" == "/api/v1/ota/flash" ]]; then
    mock_commits=$((${mock_commits:-0} + 1))
    printf '{}' > "$OBBW_OTA_BODY_FILE"
    OBBW_OTA_CURL_EXIT=56
    OBBW_OTA_HTTP_STATUS=000
    return 1
  fi
  if [[ "$method" == "GET" && "$path" == "/api/v1/ota/session" ]]; then
    printf '{"otaProtocolVersion":3,"state":"receiving","transferId":"%s","sha256":"%s","expectedBytes":8192,"sessionArch":"n16r8","sessionHardware":"legacy","sessionMachine":"legacy","sessionVersion":"1.2.3","nextOffset":%s}' "$OBBW_OTA_TRANSFER_ID" "$OBBW_OTA_IMAGE_SHA256" "$mock_offset" > "$OBBW_OTA_BODY_FILE"
    if [[ "$mock_mode" == "changed" ]]; then printf '{"transferId":"other"}' > "$OBBW_OTA_BODY_FILE"; fi
    OBBW_OTA_CURL_EXIT=0; OBBW_OTA_HTTP_STATUS=200; return 0
  fi
  if [[ "$method" == "GET" && "$path" == "/api/v1/ota" ]]; then
    if [[ "$mock_mode" == "lost-commit" ]]; then
      printf '{"state":"committed","restartPending":true,"transferId":"%s","sha256":"%s","expectedBytes":8192,"sessionArch":"n16r8","sessionHardware":"legacy","sessionMachine":"legacy","sessionVersion":"1.2.3","otaProtocolVersion":3}' "$OBBW_OTA_TRANSFER_ID" "$OBBW_OTA_IMAGE_SHA256" > "$OBBW_OTA_BODY_FILE"
    elif [[ "$mock_mode" == "wrong-commit" ]]; then
      printf '{"state":"committed","restartPending":true,"transferId":"other"}' > "$OBBW_OTA_BODY_FILE"
    else
      printf '{"state":"idle","safe":true}' > "$OBBW_OTA_BODY_FILE"
    fi
    OBBW_OTA_CURL_EXIT=0
    OBBW_OTA_HTTP_STATUS=200
    return 0
  fi
  return 1
}

# Avoid real backoff in the policy test.
obbw_ota_backoff() { :; }

mock_mode=retry
mock_patches=0
mock_offset=0
obbw_ota_upload
check test "$mock_patches" -eq 2

mock_mode=rewind
mock_patches=0
mock_offset=0
mock_ranges=""
obbw_ota_upload
check test "$mock_ranges" = '0,4096,0,4096,'

for mock_mode in stalled changed; do
  mock_patches=0; mock_offset=0
  if obbw_ota_upload; then
    echo "FAIL: $mock_mode upload accepted" >&2
    failures=$((failures + 1))
  fi
  if [[ "$mock_mode" == stalled ]]; then check test "$mock_patches" -eq 3
  else check test "$mock_patches" -eq 1
  fi
done

mock_mode=image-rewritten
mock_patches=0
mock_offset=0
if obbw_ota_upload > "$output_file" 2>&1; then
  echo 'FAIL: a rewritten image was uploaded' >&2
  failures=$((failures + 1))
fi
check test "$mock_patches" -eq 1
case "$(<"$output_file")" in
  *'The firmware image changed while the upload was running'*) ;;
  *) echo 'FAIL: a rewritten image was not diagnosed' >&2; failures=$((failures + 1)) ;;
esac
# The rewritten image above must not leak into the remaining cases.
node -e 'require("fs").writeFileSync(process.argv[1],Buffer.alloc(8192,90))' "$OBBW_OTA_IMAGE"

mock_mode=safety
mock_patches=0
mock_offset=0
if obbw_ota_upload; then
  echo 'FAIL: SAFETY_LOST was retried/accepted' >&2
  failures=$((failures + 1))
fi
check test "$mock_patches" -eq 1

mock_mode=lost-commit
obbw_ota_commit

mock_mode=wrong-commit
mock_commits=0
if obbw_ota_commit; then
  echo 'FAIL: commit belonging to another image was accepted' >&2
  failures=$((failures + 1))
fi
check test "$mock_commits" -eq 1

mock_mode=session-refused
if refused_output="$(obbw_ota_upload 2>&1)"; then
  echo 'FAIL: refused OTA session was accepted' >&2
  failures=$((failures + 1))
fi
case "$refused_output" in
  *'HTTP=409 code=OTA_SESSION_CONFLICT message=A different image owns the slot.'*) ;;
  *)
    echo 'FAIL: refused OTA session lost its actionable server error' >&2
    failures=$((failures + 1))
    ;;
esac

mock_mode=wrong-transfer
mock_patches=0
mock_offset=0
if obbw_ota_upload > "$output_file" 2>&1; then
  echo 'FAIL: a different transferId was accepted after session creation' >&2
  failures=$((failures + 1))
fi
check test "$mock_patches" -eq 0
case "$(<"$output_file")" in
  *'different or incomplete OTA session identity'*) ;;
  *) echo 'FAIL: mismatched transferId was not diagnosed' >&2; failures=$((failures + 1)) ;;
esac

mock_mode=invalid-start-offset
mock_patches=0
mock_offset=8193
if obbw_ota_upload > "$output_file" 2>&1; then
  echo 'FAIL: out-of-bounds initial OTA offset was accepted' >&2
  failures=$((failures + 1))
fi
invalid_start_output="$(<"$output_file")"
check test "$mock_patches" -eq 0
case "$invalid_start_output" in
  *'invalid nextOffset=8193 for image size 8192'*) ;;
  *) echo 'FAIL: invalid initial offset was not diagnosed' >&2; failures=$((failures + 1)) ;;
esac

mock_mode=invalid-patch-offset
mock_patches=0
mock_offset=0
if obbw_ota_upload > "$output_file" 2>&1; then
  echo 'FAIL: out-of-bounds PATCH offset was accepted' >&2
  failures=$((failures + 1))
fi
invalid_patch_output="$(<"$output_file")"
check test "$mock_patches" -eq 1
case "$invalid_patch_output" in
  *'invalid nextOffset=8193 after byte 0'*) ;;
  *) echo 'FAIL: invalid PATCH offset was not diagnosed' >&2; failures=$((failures + 1)) ;;
esac

printf '{"otaProtocolVersion":3,"state":"receiving","sessionActive":true,"transferId":"existing-transfer","sha256":"%s","expectedBytes":8192,"sessionArch":"n16r8","sessionHardware":"legacy","sessionMachine":"legacy","sessionVersion":"1.2.3"}' \
    "$OBBW_OTA_IMAGE_SHA256" > "$OBBW_OTA_BODY_FILE"
check obbw_ota_remote_owns_slot
check obbw_ota_remote_matches_image
printf '{"otaProtocolVersion":3,"state":"receiving","sessionActive":true,"transferId":"existing-transfer","sha256":"%s","expectedBytes":8192,"sessionArch":"n16r8","sessionHardware":"legacy","sessionMachine":"legacy"}' \
    "$OBBW_OTA_IMAGE_SHA256" > "$OBBW_OTA_BODY_FILE"
if obbw_ota_remote_matches_image; then
  echo 'FAIL: incomplete v2 session identity matched the image' >&2
  failures=$((failures + 1))
fi
OBBW_OTA_IMAGE_SHA256=bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb
if obbw_ota_remote_matches_image; then
  echo 'FAIL: a different image matched the resumable session' >&2
  failures=$((failures + 1))
fi
OBBW_OTA_IMAGE_SHA256=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
printf '{"otaProtocolVersion":2,"state":"receiving","sessionActive":true,"transferId":"old-server-transfer","sha256":"%s","expectedBytes":8192,"nextOffset":4096,"chunkBytes":4096,"running":{"arch":"n16r8","version":"1.2.2"}}' \
    "$OBBW_OTA_IMAGE_SHA256" > "$OBBW_OTA_BODY_FILE"
if obbw_ota_protocol_supported; then
  echo 'FAIL: profile-unaware OTA protocol v2 was accepted' >&2
  failures=$((failures + 1))
fi
if obbw_ota_remote_matches_image; then
  echo 'FAIL: legacy session missing architecture/version was adopted' >&2
  failures=$((failures + 1))
fi
printf '{"state":"idle","available":true}' > "$OBBW_OTA_BODY_FILE"
if obbw_ota_protocol_supported; then
  echo 'FAIL: monolithic legacy OTA was accepted as resumable' >&2
  failures=$((failures + 1))
fi

# Conflict decision matrix for a different image owning the update slot.
obbw_can_prompt() { return "${mock_can_prompt:-1}"; }
obbw_ota_confirm_discard() { return "${mock_discard_answer:-0}"; }
printf '{"otaProtocolVersion":3,"state":"receiving","sessionActive":true,"transferId":"existing-transfer","sha256":"cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc","expectedBytes":8192,"nextOffset":4096,"sessionArch":"n16r8","sessionHardware":"legacy","sessionMachine":"legacy","sessionVersion":"1.0.0"}' > "$OBBW_OTA_BODY_FILE"
obbw_ota_explain_conflict 2> "$output_file"
explain_output="$(<"$output_file")"
case "$explain_output" in
  *'interrupted upload at 50%'*) ;;
  *) echo 'FAIL: conflict explanation lost the upload progress' >&2
     failures=$((failures + 1)) ;;
esac
case "$explain_output" in
  *$'\033'*)
    echo 'FAIL: conflict explanation emitted color without a terminal' >&2
    failures=$((failures + 1)) ;;
esac
printf '{"otaProtocolVersion":3,"state":"staged","transferId":"existing-transfer","sha256":"cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc","expectedBytes":8192,"nextOffset":8192,"sessionArch":"n16r8","sessionHardware":"legacy","sessionMachine":"legacy","sessionVersion":"1.0.0"}' > "$OBBW_OTA_BODY_FILE"
obbw_ota_explain_conflict 2> "$output_file"
case "$(<"$output_file")" in
  *'waiting for its commit'*) ;;
  *) echo 'FAIL: staged conflict was not described as pending commit' >&2
     failures=$((failures + 1)) ;;
esac
printf '{"otaProtocolVersion":3,"state":"receiving","sessionActive":true,"transferId":"existing-transfer","sha256":"cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc","expectedBytes":8192,"nextOffset":4096,"sessionArch":"n16r8","sessionHardware":"legacy","sessionMachine":"legacy","sessionVersion":"1.0.0"}' > "$OBBW_OTA_BODY_FILE"
obbw_ota_conflict_decision 0 1 > /dev/null 2>&1
check test "$OBBW_OTA_DISCARD_REASON" = 'requested with --discard-ota-session'
obbw_ota_conflict_decision 1 0 > /dev/null 2>&1
check test "$OBBW_OTA_DISCARD_REASON" = 'assumed through --yes'
if obbw_ota_conflict_decision 0 0 > "$output_file" 2>&1; then
  echo 'FAIL: conflict was discarded without --yes or a terminal' >&2
  failures=$((failures + 1))
fi
case "$(<"$output_file")" in
  *'was kept. To replace it, re-run with --discard-ota-session'*) ;;
  *) echo 'FAIL: keeping the remote image lost its guidance' >&2
     failures=$((failures + 1)) ;;
esac
mock_can_prompt=0 mock_discard_answer=1
if obbw_ota_conflict_decision 0 0 > "$output_file" 2>&1; then
  echo 'FAIL: a declined discard still continued' >&2
  failures=$((failures + 1))
fi
case "$(<"$output_file")" in
  *'was kept'*) ;;
  *) echo 'FAIL: a declined discard lost its keep notice' >&2
     failures=$((failures + 1)) ;;
esac
mock_can_prompt=0 mock_discard_answer=0
obbw_ota_conflict_decision 0 0 > /dev/null 2>&1
check test "$OBBW_OTA_DISCARD_REASON" = 'confirmed interactively'
unset mock_can_prompt mock_discard_answer

# A wrong image names every reason, and only some of them can be overridden.
identity_case() {
  # controller's arch, board, machine and version number, 1 for a -full.bin, 1 when
  # --override can install it, then each reason
  printf '{"runningIdentityValid":%s,"running":{"arch":"%s","hardware":"%s","machine":"%s","packed":%s}}' \
      "${mock_identity:-true}" "$1" "$2" "$3" "$4" > "$OBBW_OTA_BODY_FILE"
  local problem label="$*" forceable=1 full="$5" expected="$6" reason
  problem="$(OBBW_OTA_IMAGE_HARDWARE=relay-board-r1 OBBW_OTA_IMAGE_MACHINE=linea-mini-r-r1 \
      OBBW_OTA_IMAGE_PACKED=200 OBBW_OTA_IMAGE_FULL="$full" obbw_ota_identity_problem)" || forceable=0
  shift 6
  check test "$label: $forceable" = "$label: $expected"
  check test "$label: $(grep -c '^  - ' <<<"$problem")" = "$label: ${mock_reasons:-$#}"
  for reason in "$@"; do
    [[ "$problem" == *"$reason"* ]] || {
      printf 'FAIL: %s was explained as: %s\n' "$label" "$problem" >&2
      failures=$((failures + 1))
    }
  done
}
identity_case n16r8 relay-board-r1 linea-mini-r-r1 200 0 1
identity_case n16r8 relay-board-r1 linea-mini-r-r1 100 0 1
identity_case n16r8 relay-board-r1 linea-mini-r1 200 0 1 'for another machine'
identity_case n16r8 relay-board-r1 linea-mini-r 200 0 1 'another revision of your machine, or one is missing'
identity_case n16r8 relay-board-r1 linea-mini-r-r1 201 0 1 'older than the version'
identity_case n16r8 relay-board-r1 linea-mini-r-r1 200 1 1 'the file for USB'
identity_case n16r8 relay-board-r1 linea-micra-r1 300 1 1 'for another machine' 'the file for USB' 'older than'
identity_case n16r8 relay-board-r2 linea-mini-r-r1 200 0 0 'another revision of your board, or one is missing'
identity_case n16r8 relay-board-reed-r1 linea-micra-r1 300 0 0 'another controller board' 'another machine' 'older than'
identity_case n8r2 relay-board-r1 linea-mini-r-r1 200 0 0 'another controller board'
mock_identity=false mock_reasons=0
identity_case n16r8 relay-board-r1 linea-mini-r-r1 200 0 0 'no usable Open Brew by Weight'
unset mock_identity mock_reasons

# The real POST body has only the seven public session fields, and an override when needed.
session_fields() {
  node -e 'const x=JSON.parse(require("fs").readFileSync(process.argv[1]));process.stdout.write(Object.keys(x).sort().join()+(x.override===true?"=true":""))' "$OBBW_OTA_SESSION_BODY"
}
obbw_ota_write_session_body
check test "$(session_fields)" = arch,hardware,machine,sha256,size,transferId,version
OBBW_OTA_AT_OWN_RISK=1 obbw_ota_write_session_body
check test "$(session_fields)" = arch,hardware,machine,override,sha256,size,transferId,version=true

OBBW_OTA_PRE_BOOT_ID=7
OBBW_OTA_IMAGE_DIGEST=bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb
for scenario in same-boot wrong-binary pending confirmed legacy; do
  boot=8; digest="$OBBW_OTA_IMAGE_DIGEST"; confirmed=true; result=confirmed
  case "$scenario" in
    same-boot) boot=7; result=restart-pending ;;
    wrong-binary) digest="$OBBW_OTA_IMAGE_SHA256"; result=different-image ;;
    pending) confirmed=false; result=confirmation-pending ;;
    legacy) digest=""; result=unverified ;;
  esac
  printf '{"bootId":%s,"confirmed":%s,"running":{"version":"1.2.3","arch":"n16r8","imageSha256":"%s"}}' \
      "$boot" "$confirmed" "$digest" > "$OBBW_OTA_BODY_FILE"
  obbw_ota_boot_result
  check test "$OBBW_OTA_BOOT_RESULT" = "$result"
done

# Only a packaged release leaves proof that it started, beside its folder.
release_root="$(mktemp -d "${TMPDIR:-/tmp}/openbrewbyweight-ota-cli-release.XXXXXX")"
trap 'rm -rf "$release_root"; rm -f "$body_file" "$image_file" "$chunk_file" "$session_file" "$output_file"' EXIT
obbw_ota_note_installed
check test ! -e "$(dirname -- "$image_file").installed"
mkdir -p "$release_root/artifacts/release/v1.2.3"
OBBW_OTA_IMAGE="$release_root/artifacts/release/v1.2.3/x-ota.bin"
obbw_ota_note_installed
check test "$(cat "$release_root/artifacts/release/v1.2.3.installed")" = "$OBBW_OTA_IMAGE_SHA256"

# One forced in with --override doesn't count as tried.
rm "$release_root/artifacts/release/v1.2.3.installed"
OBBW_OTA_OVERRIDE=1 obbw_ota_note_installed
check test ! -e "$release_root/artifacts/release/v1.2.3.installed"

# The whole command, against a controller that runs another machine's newer firmware:
# refused before anything is sent, --yes included, until --override says otherwise.
node - "$repo_root/scripts/image_tag.js" "$release_root" <<'EOF'
const fs = require('fs'), crypto = require('crypto');
const {fullImageApp} = require(process.argv[2]), root = process.argv[3];
const app = Buffer.alloc(8192, 0x5a);
app[0] = 0xe9; app[12] = 9; app[13] = 0; app[23] = 1;
app.writeUInt32LE(0xabcd5432, 32);
app.fill(0, 80, 112); app.write('openbrewbyweight', 80);
app.write('OPENBREWBYWEIGHT_FW_TAG_V2|arch=n16r8|hw=relay-r1|machine=micra-r1|ver=1.2.3|packed=200|END', 320);
crypto.createHash('sha256').update(app.subarray(0, -32)).digest().copy(app, app.length - 32);
fs.writeFileSync(root + '/x-ota.bin', app);
// A whole flash: bootloader, partition table with data and app entries, and the app.
const flash = Buffer.alloc(0x20000 + app.length, 0xff);
flash.fill(0, 0, 64); flash[0] = 0xe9;
[[1, 2, 0x9000, 0x5000], [0, 0x10, 0x20000, 0x380000]].forEach(([type, subtype, at, size], i) => {
  const entry = flash.subarray(0x8000 + i * 32, 0x8020 + i * 32);
  entry.fill(0); entry.set([0xaa, 0x50, type, subtype]);
  entry.writeUInt32LE(at, 4); entry.writeUInt32LE(size, 8);
});
app.copy(flash, 0x20000);
fs.writeFileSync(root + '/x-full.bin', flash);
if (!fullImageApp(flash).equals(app) || fullImageApp(app) || fullImageApp(flash.subarray(0, 0x6000)))
  process.exit(1);
EOF
cd "$repo_root"
posted=""
obbw_ota_request() {
  OBBW_OTA_CURL_EXIT=0 OBBW_OTA_HTTP_STATUS=200
  if [[ "$1 $2" == 'GET /api/v1/ota' ]]; then
    printf '{"otaProtocolVersion":3,"available":true,"safe":true,"state":"idle","bootId":7,"runningIdentityValid":true,"running":{"arch":"n16r8","hardware":"%s","machine":"%s","version":"1.3.0","packed":%s}}' \
        "${mock_board:-relay-r1}" "$mock_machine" "$mock_packed" > "$OBBW_OTA_BODY_FILE"
    return 0
  fi
  posted="$posted$1 $2;"
  cp "$OBBW_OTA_SESSION_BODY" "$release_root/sent.json"
  printf '{"error":"INVALID_OTA_SESSION"}' > "$OBBW_OTA_BODY_FILE"
  OBBW_OTA_HTTP_STATUS=422
}
run_ota() {
  # image, yes, override; sets run_output
  posted="" run_output=""
  if obbw_ota_run "$release_root/$1" n16r8 host password "$2" 0 0 0 "$3" > "$output_file" 2>&1; then
    echo "FAIL: $* ended well" >&2
    failures=$((failures + 1))
  fi
  run_output="$(<"$output_file")"
  obbw_ota_cleanup
}
says() {
  [[ "$run_output" == *"$1"* ]] || {
    printf 'FAIL: "%s" is missing in: %s\n' "$1" "$run_output" >&2
    failures=$((failures + 1))
  }
}
mock_machine=mini-r-r1 mock_packed=300
for yes in 0 1; do
  run_ota x-full.bin "$yes" 0
  check test -z "$posted"
  says 'for another machine'; says 'the file for USB'; says 'older than the version'
  says '--override installs this one at your own risk'
done
run_ota x-full.bin 1 1
check test "$posted" = 'POST /api/v1/ota/session;'
says 'HIGH RISK'; says "doesn't support --override yet"
check node -e 'const x=require(process.argv[1]);if(x.override!==true||x.size!==8192||x.machine!=="micra-r1")process.exit(1)' "$release_root/sent.json"
# Another board isn't installed whatever the flags are.
mock_board=relay-reed-r1
run_ota x-ota.bin 1 1
check test -z "$posted"
says "--override can't install this one"
# An image that matches is sent as always, with the flag or without it.
unset mock_board
mock_machine=micra-r1 mock_packed=200
for override in 0 1; do
  run_ota x-ota.bin 1 "$override"
  check test "$posted" = 'POST /api/v1/ota/session;'
  check node -e 'if("override" in JSON.parse(require("fs").readFileSync(process.argv[1])))process.exit(1)' "$release_root/sent.json"
  [[ "$run_output" != *'HIGH RISK'* ]] || { echo 'FAIL: a matching image got the warning' >&2; failures=$((failures + 1)); }
done

if (( failures != 0 )); then
  exit 1
fi
echo 'OTA CLI resilience: retry and reconciliation policy OK'
