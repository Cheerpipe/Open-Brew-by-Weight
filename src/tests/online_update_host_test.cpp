// Online updates against the real OTA service and a fake GitHub.
#define OPEN_BREW_BY_WEIGHT_HOST_TEST
#define OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST
#define OPEN_BREW_BY_WEIGHT_OTA_HOST_TEST

#include "../OpenBrewByWeightOta.cpp"
#include "../OpenBrewByWeightOnlineUpdate.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace openbrewbyweight {
struct OtaHostTestAccess {
  static std::unique_ptr<OpenBrewByWeightOta> fresh() {
    std::unique_ptr<OpenBrewByWeightOta> ota(new OpenBrewByWeightOta);
    ota->begin();
    std::strcpy(ota->runningTag_.arch, "n16r8");
    std::strcpy(ota->runningTag_.hardware, "relay-x1");
    std::strcpy(ota->runningTag_.machine, "la-marzocco-linea-micra");
    return ota;
  }
};
}  // namespace openbrewbyweight

using namespace openbrewbyweight;

#define CHECK(condition) do { if (!(condition)) { \
  std::cerr << __func__ << ':' << __LINE__ << ": " << #condition << '\n'; \
  std::exit(EXIT_FAILURE); \
} } while (false)

namespace {

const std::string kRepository = "Cheerpipe/Open-Brew-by-Weight";
const std::string kSite = "https://github.com/" + kRepository + "/releases/";
const std::string kLatest = kSite + "latest/download/online-update.json";
const std::string kList = "https://github.com/" + kRepository + "/releases.atom";
const std::string kStorage = "https://release-assets.githubusercontent.com/";
const std::string kDigest(64, 'a');
const std::string kStagedDigest = [] {
  std::string hex;
  for (int i = 0; i < 32; ++i) hex += "ab";
  return hex;
}();

OtaImageTag controller(const char *version = "90.0.0",
                       const char *machine = "la-marzocco-linea-micra") {
  OtaImageTag tag{};
  std::strcpy(tag.arch, "n16r8");
  std::strcpy(tag.hardware, "relay-x1");
  std::strcpy(tag.machine, machine);
  CHECK(parseOnlineVersion(version, tag.packed));
  return tag;
}

struct Build {
  std::string machine = "la-marzocco-linea-micra", arch = "n16r8", hardware = "relay-x1";
  std::string build = "90.1.0+abc1234", sha256 = kDigest, imageSha256 = kStagedDigest;
  std::string file = "openbrewbyweight-ota.bin", size = "100000", untested = "false";
  std::string json() const {
    return "{\"arch\":\"" + arch + "\",\"hardware\":\"" + hardware + "\",\"machine\":\"" +
           machine + "\",\"build\":\"" + build + "\",\"size\":" + size + ",\"sha256\":\"" +
           sha256 + "\",\"imageSha256\":\"" + imageSha256 + "\",\"file\":\"" + file +
           "\",\"untested\":" + untested + "}";
  }
};

std::string document(const std::vector<Build> &builds, const std::string &version = "90.1.0",
                     const std::string &format = "1",
                     const std::string &notes = "[{\"title\":\"\",\"text\":\"Faster.\",\"body\":\"Hi.\"}]") {
  std::string json = "{\"format\":" + format + ",\"version\":\"" + version +
                     "\",\"released\":\"2027-01-05\",\"notes\":" + notes + ",\"builds\":[";
  for (size_t i = 0; i < builds.size(); ++i) json += (i ? "," : "") + builds[i].json();
  return json + "]}";
}

OnlineUpdateError parse(const std::string &json, OnlineReleaseFile &release,
                        const OtaImageTag &running = controller()) {
  return parseOnlineUpdateFile(json.c_str(), running, release);
}

void testVersions() {
  uint32_t older = 0, newer = 0;
  CHECK(parseOnlineVersion("2.9.0", older) && parseOnlineVersion("2.10.0", newer));
  CHECK(older == (2U << 24 | 9U << 16) && newer > older);
  CHECK(parseOnlineVersion("255.255.65535", newer) && newer == UINT32_MAX);
  for (const char *bad : {"", "2", "2.9", "2.9.0.1", "2.9.0 ", " 2.9.0", "v2.9.0", "02.9.0",
                          "2.9.00", "256.0.0", "2.256.0", "2.9.65536", "2.9.999999999999",
                          "2..0", "2.9.0-beta", "-2.9.0", "2.9.0+x"})
    CHECK(!parseOnlineVersion(bad, newer));
  CHECK(!parseOnlineVersion(nullptr, newer));
}

void testAddresses() {
  const char *repository = kRepository.c_str();
  for (const std::string &good : {kLatest, kList, kSite + "download/v2.9.0/a-ota.bin",
                                  kStorage + "x?sig=1", std::string("https://objects.githubusercontent.com/")})
    CHECK(onlineUpdateUrlAllowed(good.c_str(), repository));
  for (const std::string &bad :
       {std::string(""), "http://github.com/" + kRepository + "/releases/x",
        std::string("https://github.com/someone/else/releases/x"),
        std::string("https://github.com/someone/else/releases.atom"),
        "https://github.com/" + kRepository + "-evil/releases/x", kSite + "../../../x/y",
        std::string("https://githubusercontent.com/x"),
        std::string("https://evil-githubusercontent.com/x"),
        std::string("https://a.githubusercontent.com.evil.com/x"),
        std::string("https://a.githubusercontent.com:8443/x"),
        std::string("https://a.githubusercontent.com@evil.com/x"),
        std::string("https://evil.com/a.githubusercontent.com/"),
        std::string("https://.githubusercontent.com/x"),
        std::string("https://a.githubusercontent.com"),
        std::string("http://a.githubusercontent.com/x")})
    CHECK(!onlineUpdateUrlAllowed(bad.c_str(), repository));
}

void testOnlyThisMachine() {
  const char *machines[] = {"la-marzocco-linea-micra", "la-marzocco-linea-mini",
                            "la-marzocco-linea-mini-r", "rancilio-silvia-pro-x",
                            "rancilio-silvia-pro-x-reed"};
  std::vector<Build> builds;
  for (const char *machine : machines) {
    Build build;
    build.machine = machine;
    build.file = std::string("openbrewbyweight-") + machine + "-UNTESTED-ota.bin";
    build.untested = "true";
    builds.push_back(build);
  }
  OnlineReleaseFile release;
  for (const char *machine : machines) {
    CHECK(parse(document(builds), release, controller("90.0.0", machine)) == OnlineUpdateError::NONE);
    CHECK(release.file == std::string("openbrewbyweight-") + machine + "-UNTESTED-ota.bin");
    CHECK(release.untested && release.size == 100000 && release.packed == (90U << 24 | 1U << 16));
    // Whole: the Web UI reads the version's entry from another field.
  CHECK(std::string(release.notes) ==
        "[{\"title\":\"\",\"text\":\"Faster.\",\"body\":\"Hi.\"}]");
  }
  CHECK(parse(document(builds), release, controller("90.0.0", "la-marzocco")) ==
        OnlineUpdateError::NO_BUILD);
  CHECK(std::string(release.version) == "90.1.0" && release.file[0] == '\0');
  Build other = builds[0];
  other.arch = "n8r8";
  CHECK(parse(document({other}), release) == OnlineUpdateError::NO_BUILD);
  other = builds[0];
  other.hardware = "relay-x2";
  CHECK(parse(document({other}), release) == OnlineUpdateError::NO_BUILD);
  CHECK(parse(document({builds[0], builds[0]}), release) == OnlineUpdateError::BAD_FILE);
}

void testEveryFieldIsChecked() {
  OnlineReleaseFile release;
  CHECK(parse(document({Build{}}), release) == OnlineUpdateError::NONE);
  const std::vector<std::function<void(Build &)>> changes = {
      [](Build &b) { b.build = "90.1.1+abc1234"; }, [](Build &b) { b.build = "90.1.0"; },
      [](Build &b) { b.build = "90.1.0-dirty+abc"; }, [](Build &b) { b.build = ""; },
      [](Build &b) { b.build = "90.1.0+" + std::string(OTA_VERSION_CAPACITY, 'a'); },
      [](Build &b) { b.sha256.pop_back(); }, [](Build &b) { b.sha256 += "a"; },
      [](Build &b) { b.sha256[3] = 'A'; }, [](Build &b) { b.sha256[3] = 'g'; },
      [](Build &b) { b.imageSha256.pop_back(); }, [](Build &b) { b.imageSha256[0] = ' '; },
      [](Build &b) { b.file = ""; }, [](Build &b) { b.file = "../x-ota.bin"; },
      [](Build &b) { b.file = "a/b-ota.bin"; }, [](Build &b) { b.file = "a..b-ota.bin"; },
      [](Build &b) { b.file = ".x-ota.bin"; }, [](Build &b) { b.file = "a?b=1"; },
      [](Build &b) { b.file = "%2e%2e"; },
      [](Build &b) { b.size = "0"; }, [](Build &b) { b.size = "-1"; },
      [](Build &b) { b.size = "1.5"; }, [](Build &b) { b.size = "4294967296"; },
      [](Build &b) { b.size = "\"100000\""; }, [](Build &b) { b.untested = "\"no\""; },
      [](Build &b) { b.untested = "null"; }, [](Build &b) { b.machine = ""; },
      [](Build &b) { b.machine = "la marzocco"; }, [](Build &b) { b.arch = ""; }};
  for (const auto &change : changes) {
    Build build;
    change(build);
    CHECK(parse(document({build}), release) == OnlineUpdateError::BAD_FILE);
  }
  const std::string good = document({Build{}});
  for (const std::string &bad :
       {std::string(""), std::string("<!DOCTYPE html><html></html>"), std::string("null"),
        std::string("[]"), std::string("{}"), good + "x", good.substr(0, good.size() - 1),
        document({Build{}}, "90.1"), document({Build{}}, "90.01.0"), document({Build{}}, "90.1.0", "2"),
        document({Build{}}, "90.1.0", "\"1\""),
        document({Build{}}, "90.1.0", "1",
                 "[{\"title\":\"\",\"text\":\"" + std::string(ONLINE_UPDATE_FILE_MAX, 'x') + "\"}]"),
        std::string(200, '[') + std::string(200, ']')})
    CHECK(parse(bad, release) == OnlineUpdateError::BAD_FILE);
}

// Nothing in the texts can keep a version from being installed.
void testNotesNeverStopAnUpdate() {
  OnlineReleaseFile release;
  const std::string fine = "[{\"title\":\"\",\"text\":\"x\"}]", big(ONLINE_UPDATE_MORE_CAPACITY, 'x');
  const auto with = [](const std::string &notes) { return document({Build{}}, "90.1.0", "1", notes); };
  std::string nine = "[";
  for (int i = 0; i < 9; ++i) nine += (i ? "," : "") + fine.substr(1, fine.size() - 2);
  for (const std::string &bad :
       {std::string("\"x\""), std::string("null"), std::string("[\"x\"]"),
        std::string("[{\"title\":1,\"text\":\"x\"}]"), nine + "]",
        "[{\"title\":\"\",\"text\":\"" + std::string(5000, 'x') + "\"}]", "[],\"more\":\"" + big + "\"",
        std::string("[],\"more\":7")}) {
    CHECK(parse(with(bad), release) == OnlineUpdateError::NONE);
    CHECK(release.notesLost && release.size == 100000);
    CHECK(std::string(release.notes) == "[]" && std::string(release.more) == "\"\"");
  }
  // The same text arrives whole when it fits, however it's written.
  const std::string text = std::string(20000, 'x') + "\\n\\\"\xF0\x9F\x8E\xAD";
  CHECK(parse(with(fine + ",\"more\":\"" + text + "\""), release) == OnlineUpdateError::NONE);
  CHECK(!release.notesLost && release.notes == fine && release.more == "\"" + text + "\"");
  CHECK(parse(with(fine), release) == OnlineUpdateError::NONE);
  CHECK(!release.notesLost && std::string(release.more) == "\"\"");
}

std::string list(const std::vector<std::string> &tags) {
  std::string feed = "<feed><id>tag:github.com,2008:https://github.com/" + kRepository +
                     "/releases</id>";
  for (const std::string &tag : tags)
    feed += "<entry><id>tag:github.com,2008:Repository/1308835467/" + tag +
            "</id><link href=\"" + kSite + "tag/" + tag + "\"/><content>"
            "&lt;id>tag:github.com,2008:Repository/1/v200.0.0&lt;/id></content></entry>";
  return feed + "</feed>";
}

void testTagsAreFoundAcrossPieces() {
  const std::string feed = list({"v90.9.0", "v90.10.0", "nightly"});
  for (size_t piece : {size_t(1), size_t(7), feed.size()}) {
    OnlineTagScanner tags;
    for (size_t at = 0; at < feed.size(); at += piece)
      tags.feed(reinterpret_cast<const uint8_t *>(feed.data()) + at,
                std::min(piece, feed.size() - at));
    CHECK(tags.releases() == 3 && std::string(tags.version()) == "90.10.0");
    CHECK(tags.highest() == (90U << 24 | 10U << 16));
  }
  OnlineTagScanner none;
  const std::string id = "<id>tag:github.com,2008:Repository/1/";
  const std::string bad = id + "</id>" + id + "2.9.0</id>" + id + "v" + std::string(60, '9') +
                          "</id><id><id>tag:github.com,2008:Repository/";
  none.feed(reinterpret_cast<const uint8_t *>(bad.data()), bad.size());
  CHECK(none.highest() == 0);
}

struct Answer {
  int status = 200;
  std::string body;
  std::string location;
  int64_t length = -2;  // -2: the body's real length
};

// GitHub, and everything around the download that may go wrong.
struct Github : OnlineUpdateLink {
  std::map<std::string, Answer> answers;
  std::vector<std::string> asked;
  std::vector<uint32_t> offsets;
  std::string current, next;
  const Answer *answer = nullptr;
  size_t position = 0, openedAt = 0, piece = 1500;
  size_t breakEvery = SIZE_MAX, sinceOpen = 0, stalls = 0;
  size_t stopAtByte = SIZE_MAX, delivered = 0, stallAtByte = SIZE_MAX;
  bool offline = false, ignoreRange = false;
  // A cut once this many bytes arrived: it lasts outageMs, and new requests get
  // outageStatus meanwhile (0: nobody answers).
  size_t outageAtByte = SIZE_MAX;
  uint32_t outageMs = 0, outageSinceMs = 0;
  int outageStatus = 0;
  std::function<void()> whileWaiting;  // what someone does before the next try
  OnlineUpdateError stopped = OnlineUpdateError::NONE;
  uint32_t reported = 0, readMs = 0;

  int open(const char *url, uint32_t offset) override {
    hostMillis += 10;
    asked.push_back(url);
    offsets.push_back(offset);
    current = url;
    unanswered = offline;
    if (offline) return 0;
    if (outageSinceMs != 0 && hostMillis - outageSinceMs < outageMs) {
      unanswered = outageStatus == 0;
      return outageStatus;
    }
    static const Answer notFound{404, "", "", -2};
    const auto found = answers.find(current);
    answer = found == answers.end() ? &notFound : &found->second;
    position = openedAt = ignoreRange ? 0 : offset;
    sinceOpen = 0;
    return answer->status == 200 && offset != 0 && !ignoreRange ? 206 : answer->status;
  }
  int64_t length() const override {
    return answer->length != -2 ? answer->length
                                : static_cast<int64_t>(answer->body.size() - openedAt);
  }
  const char *location() const override { return answer->location.c_str(); }
  int read(uint8_t *buffer, size_t capacity) override {
    if (delivered >= stallAtByte) {
      hostMillis += 500;
      CHECK(++stalls < 1000);  // Someone always gives up.
      return NOTHING_YET;
    }
    hostMillis += readMs;
    if (sinceOpen >= breakEvery) return BROKEN;
    if (outageSinceMs == 0 && delivered >= outageAtByte) {
      outageSinceMs = hostMillis;
      return BROKEN;
    }
    const size_t got = std::min({capacity, piece, answer->body.size() - position});
    std::memcpy(buffer, answer->body.data() + position, got);
    position += got;
    sinceOpen += got;
    delivered += got;
    if (delivered >= stopAtByte) stopped = OnlineUpdateError::BUSY;
    return static_cast<int>(got);
  }
  void rest() override {
    hostMillis += 100;
    if (whileWaiting) std::exchange(whileWaiting, nullptr)();
  }
  OnlineUpdateError stop() override { return stopped; }
  uint32_t now() const override { return hostMillis; }
  void progress(uint32_t received) override { reported = received; }
  std::vector<std::string> notes;
  bool unanswered = false;
  void note(bool problem, const char *format, ...) override {
    char text[ONLINE_UPDATE_NOTE_CAPACITY];
    va_list arguments;
    va_start(arguments, format);
    const int length = std::vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    CHECK(length > 0 && length < static_cast<int>(sizeof(text)));  // The log never cuts one.
    notes.push_back((problem ? "! " : "") + std::string(text));
  }
  bool noted(const char *text) const {
    return std::any_of(notes.begin(), notes.end(),
                       [&](const std::string &note) { return note.find(text) != std::string::npos; });
  }

  // What a person sees names a kind of failure: the log always has its cause, or the
  // connection's own line when nobody answered.
  OnlineUpdateError explained(OnlineUpdateError error) {
    if (error != OnlineUpdateError::NONE && error != OnlineUpdateError::CANCELLED &&
        error != OnlineUpdateError::BUSY)
      CHECK(unanswered || noted("! "));
    return error;
  }

  // A finished version, reached through the redirects GitHub really uses.
  void finished(const std::string &json, const std::string &version) {
    answers[kLatest] = {302, "", kSite + "download/v" + version + "/online-update.json", -2};
    published(json, version);
  }
  void published(const std::string &json, const std::string &version) {
    answers[kSite + "download/v" + version + "/online-update.json"] = {302, "", kStorage + version, -2};
    answers[kStorage + version] = {200, json, "", -2};
  }
};

OnlineUpdateRequest request(bool beta = false, const char *running = "90.0.0") {
  OnlineUpdateRequest result;
  result.repository = kRepository.c_str();
  result.running = controller(running);
  result.beta = beta;
  return result;
}

Build versioned(const std::string &version) {
  Build build;
  build.build = version + "+abc1234";
  return build;
}

struct Checked {
  Github github;
  std::unique_ptr<OnlineUpdateWork> work{new OnlineUpdateWork};
  OnlineUpdateCheck run(const OnlineUpdateRequest &wanted) {
    github.notes.clear();
    const OnlineUpdateCheck check = runOnlineCheck(github, *work, wanted);
    github.explained(check.error);
    return check;
  }
};

std::string offered(const OnlineUpdateCheck &check) {
  return check.offer == nullptr ? "" : std::string(check.offer->version) +
                                           (check.offer->beta ? " beta" : "");
}

void testWhichVersionIsOffered() {
  Checked t;
  t.github.finished(document({versioned("90.10.0")}, "90.10.0"), "90.10.0");
  OnlineUpdateCheck check = t.run(request(false, "90.9.0"));
  CHECK(check.error == OnlineUpdateError::NONE && offered(check) == "90.10.0" && !check.runningBeta);
  CHECK(t.github.asked.size() == 3);  // Betas are never asked about unless wanted.
  check = t.run(request(false, "90.10.0"));
  CHECK(offered(check).empty() && check.error == OnlineUpdateError::NONE && !check.runningBeta);
  check = t.run(request(false, "90.11.0"));
  CHECK(offered(check).empty() && check.error == OnlineUpdateError::NONE && check.runningBeta);

  // A beta, then the same version finished, for a controller already on it.
  t.github.answers[kList] = {200, list({"v90.11.0", "v90.10.0", "v90.9.0"}), "", -2};
  t.github.published(document({versioned("90.11.0")}, "90.11.0"), "90.11.0");
  CHECK(offered(t.run(request(false, "90.9.0"))) == "90.10.0");
  CHECK(offered(t.run(request(true, "90.9.0"))) == "90.11.0 beta");
  CHECK(offered(t.run(request(true, "90.11.0"))).empty());
  t.github.finished(document({versioned("90.11.0")}, "90.11.0"), "90.11.0");
  check = t.run(request(true, "90.11.0"));
  CHECK(offered(check).empty() && !check.runningBeta);
  CHECK(offered(t.run(request(true, "90.9.0"))) == "90.11.0");

  // A fix to the finished version, newer than nothing the beta has.
  t.github.finished(document({versioned("90.10.1")}, "90.10.1"), "90.10.1");
  CHECK(offered(t.run(request(false, "90.10.0"))) == "90.10.1");
  CHECK(offered(t.run(request(true, "90.10.0"))) == "90.11.0 beta");
}

void testOnlyBetasPublished() {
  Checked t;
  OnlineUpdateCheck check = t.run(request());
  CHECK(check.error == OnlineUpdateError::NONE && offered(check).empty() && check.runningBeta);
  t.github.answers[kList] = {200, list({"v90.1.0"}), "", -2};
  t.github.published(document({versioned("90.1.0")}), "90.1.0");
  CHECK(offered(t.run(request(true))) == "90.1.0 beta");
  // Published without the file, for example by an older tool.
  t.github.answers.erase(kSite + "download/v90.1.0/online-update.json");
  check = t.run(request(true));
  CHECK(offered(check).empty() && check.error == OnlineUpdateError::NONE);
  // The file of another version under this one's address.
  t.github.published(document({versioned("90.2.0")}, "90.2.0"), "90.1.0");
  CHECK(t.run(request(true)).error == OnlineUpdateError::BAD_FILE);
}

void testCheckFailures() {
  Checked t;
  t.github.finished(document({versioned("90.1.0")}), "90.1.0");
  Answer &file = t.github.answers[kStorage + "90.1.0"];
  const std::string good = file.body;
  const auto error = [&] { return t.run(request()).error; };
  file.status = 429;
  CHECK(error() == OnlineUpdateError::SERVER);
  file = {200, "<html>Sign in to this Wi-Fi</html>", "", -2};
  CHECK(error() == OnlineUpdateError::BAD_FILE);
  file = {200, good, "", static_cast<int64_t>(good.size()) + 1};
  CHECK(error() == OnlineUpdateError::NO_INTERNET);
  file = {200, good, "", -1};  // GitHub may not declare a length.
  CHECK(error() == OnlineUpdateError::NONE);
  file = {200, document({versioned("90.1.0")}, "90.1.0", "1", "7"), "", -2};
  CHECK(error() == OnlineUpdateError::NONE && t.github.noted("! 90.1.0 is offered without all its notes"));
  file = {200, good + std::string(1, '\0'), "", -2};
  CHECK(error() == OnlineUpdateError::BAD_FILE);
  file = {200, std::string(ONLINE_UPDATE_FILE_MAX + 1, ' '), "", -2};
  CHECK(error() == OnlineUpdateError::BAD_FILE);
  file = {302, "", "https://evil.example/online-update.json", -2};
  const size_t asked = t.github.asked.size();
  CHECK(error() == OnlineUpdateError::BAD_FILE);
  CHECK(t.github.asked.size() == asked + 3);  // Never contacts the other site.
  CHECK(t.github.noted("! address refused: https://evil.example/online-update.json"));
  file.location = "https://evil.example/x?sig=secret";
  CHECK(error() == OnlineUpdateError::BAD_FILE && !t.github.noted("secret"));
  file = {302, "", kStorage + "90.1.0", -2};
  const size_t circle = t.github.asked.size();
  CHECK(error() == OnlineUpdateError::SERVER);  // Redirects in a circle.
  CHECK(t.github.asked.size() == circle + 1 + ONLINE_UPDATE_REDIRECTS);
  file = {302, "", kStorage + std::string(ONLINE_UPDATE_URL_CAPACITY, 'x'), -2};
  CHECK(error() == OnlineUpdateError::SERVER);
  file = {200, good, "", -2};
  t.github.breakEvery = 100;
  t.github.piece = 50;
  CHECK(error() == OnlineUpdateError::NO_INTERNET);
  t.github.breakEvery = SIZE_MAX;
  t.github.stallAtByte = 0;
  CHECK(error() == OnlineUpdateError::NO_INTERNET);
  t.github.stallAtByte = SIZE_MAX;
  t.github.offline = true;
  CHECK(error() == OnlineUpdateError::NO_INTERNET);
  t.github.stopped = OnlineUpdateError::CANCELLED;
  CHECK(error() == OnlineUpdateError::CANCELLED);
}

void testBetaTroubleKeepsTheFinishedVersion() {
  Checked t;
  t.github.finished(document({versioned("90.1.0")}), "90.1.0");
  t.github.answers[kList] = {403, "", "", -2};
  OnlineUpdateCheck check = t.run(request(true));
  CHECK(check.error == OnlineUpdateError::NONE && offered(check) == "90.1.0");
  check = t.run(request(true, "90.1.0"));
  CHECK(check.error == OnlineUpdateError::SERVER && offered(check).empty());
  // A list without an end isn't read forever.
  t.github.answers[kList] = {200, std::string(ONLINE_UPDATE_RELEASES_MAX + 1, ' '), "", -2};
  CHECK(t.run(request(true, "90.1.0")).error == OnlineUpdateError::SERVER);
  // The finished version has nothing for this machine and the beta does.
  Build other = versioned("90.1.0");
  other.machine = "la-marzocco-linea-mini";
  t.github.finished(document({other}), "90.1.0");
  CHECK(t.run(request()).error == OnlineUpdateError::NO_BUILD);
  t.github.answers[kList] = {200, list({"v90.2.0"}), "", -2};
  t.github.published(document({versioned("90.2.0")}, "90.2.0"), "90.2.0");
  check = t.run(request(true));
  CHECK(check.error == OnlineUpdateError::NONE && offered(check) == "90.2.0 beta");
}

void reset(esp_ota_img_states_t state = ESP_OTA_IMG_VALID) {
  ota_host::reset();
  persistence_host::reset();
  ota_host::state = state;
  g_hostFlashIoMutexAvailable = true;
  hostMillis = 100;
}

std::string hash(const std::string &bytes) {
  psa_hash_operation_t operation = PSA_HASH_OPERATION_INIT;
  psa_hash_setup(&operation, PSA_ALG_SHA_256);
  psa_hash_update(&operation, reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
  uint8_t digest[32];
  size_t length = 0;
  psa_hash_finish(&operation, digest, sizeof(digest), &length);
  char hex[65];
  sha256Hex(digest, hex);
  return hex;
}

// A published version with a whole image behind it, ready to be installed.
struct Install : Checked {
  std::string image, imageUrl;
  Build build;
  std::unique_ptr<OpenBrewByWeightOta> ota;
  OnlineUpdateCheck check;

  // Someone accepted another machine's older file, and then discarded it.
  void overrideOnce() {
    OtaSessionIdentity file{};
    file.size = 65536;
    std::strcpy(file.sha256, kDigest.c_str());
    std::strcpy(file.arch, "n16r8");
    std::strcpy(file.hardware, "relay-x1");
    std::strcpy(file.machine, "la-marzocco-linea-mini");
    std::strcpy(file.version, "1.0.0");
    std::strcpy(file.transferId, "at-own-risk-0123456");
    CHECK(ota->createSession(file, hostMillis) == OtaResult::ARCH_MISMATCH);
    CHECK(ota->createSession(file, hostMillis, true) == OtaResult::OK);
    CHECK(ota->discard() == OtaResult::OK);
  }

  explicit Install(const std::string &version = "90.1.0", const std::string &tagMachine = "",
                   size_t size = 5 * OTA_TRANSFER_CHUNK_BYTES + 31,
                   std::optional<uint32_t> tagPacked = std::nullopt) {
    reset();
    ota = OtaHostTestAccess::fresh();
    build = versioned(version);
    image.assign(size, '\xA5');
    std::fill(image.begin(), image.begin() + OTA_IMAGE_PREFIX_BYTES, '\0');
    image[0] = static_cast<char>(OTA_ESP_IMAGE_MAGIC);
    image[12] = 9;
    const uint32_t magic = OTA_APP_DESC_MAGIC;
    std::memcpy(&image[OTA_APP_DESC_OFFSET], &magic, sizeof(magic));
    std::strcpy(&image[OTA_APP_DESC_PROJECT_NAME_OFFSET], OTA_EXPECTED_PROJECT_NAME);
    char prefix[OTA_TAG_PREFIX_CAPACITY];
    otaTagPrefix(prefix, sizeof(prefix));
    uint32_t packed = 0;
    CHECK(parseOnlineVersion(version.c_str(), packed));
    const std::string tag = std::string(prefix) + "arch=n16r8|hw=relay-x1|machine=" +
                            (tagMachine.empty() ? build.machine : tagMachine) + "|ver=" +
                            build.build + "|packed=" + std::to_string(tagPacked.value_or(packed)) + "|END";
    image.replace(512, tag.size(), tag);
    build.size = std::to_string(image.size());
    build.sha256 = hash(image);
    imageUrl = kStorage + "image";
    github.answers[kSite + "download/v" + version + "/" + build.file] = {302, "", imageUrl, -2};
    github.answers[imageUrl] = {200, image, "", -2};
    publish(version);
  }
  void publish(const std::string &version = "90.1.0") {
    github.finished(document({build}, version), version);
  }
  OnlineUpdateError run(const char *version = "90.1.0") {
    github.notes.clear();
    return github.explained(runOnlineInstall(github, *work, request(), version, *ota, check));
  }
  // Nothing half-installed: the controller keeps its firmware and may try again.
  void expectUntouched() {
    const OtaStatusSnapshot status = ota->snapshot();
    CHECK(!status.stagedValid && !status.sessionActive && !status.busy);
    CHECK(status.state != OtaState::COMMITTED && !ota_host::active);
    CHECK(ota_host::invalidHandles == 0);
  }
};

void testInstall() {
  Install t;
  CHECK(t.run() == OnlineUpdateError::NONE);
  CHECK(t.ota->snapshot().state == OtaState::COMMITTED);
  CHECK(std::equal(t.image.begin(), t.image.end(),
                   reinterpret_cast<const char *>(ota_host::flash.data())));
  CHECK(t.github.reported == t.image.size());
  CHECK(t.github.noted("downloaded 320 KiB in ") && !t.github.noted("! "));
  CHECK(std::count(t.github.asked.begin(), t.github.asked.end(), t.imageUrl) == 1);
}

void testInstallSurvivesCuts() {
  Install t;
  t.github.breakEvery = 100001;
  CHECK(t.run() == OnlineUpdateError::NONE);
  CHECK(t.ota->snapshot().state == OtaState::COMMITTED);
  CHECK(std::equal(t.image.begin(), t.image.end(),
                   reinterpret_cast<const char *>(ota_host::flash.data())));
  uint32_t last = 0;
  for (uint32_t offset : t.github.offsets) {
    CHECK(offset % OTA_WRITE_ALIGNMENT == 0 && offset >= last);
    last = offset;
  }
  CHECK(last > 0);
  // The network gives almost nothing each time: it stops trying.
  Install hopeless;
  hopeless.github.breakEvery = 20000;
  CHECK(hopeless.run() == OnlineUpdateError::NO_INTERNET);
  hopeless.expectUntouched();
  // A server that ignores where to continue must not repeat the start.
  Install ignored;
  ignored.github.breakEvery = 100001;
  ignored.github.ignoreRange = true;
  CHECK(ignored.run() == OnlineUpdateError::SERVER);
  ignored.expectUntouched();
}

void testInstallWaitsOutAnOutage() {
  // Wi-Fi up without internet fails at once, and GitHub may be overloaded: both
  // pass by themselves, so what already arrived isn't thrown away.
  for (int status : {0, 429, 500, 503}) {
    Install t;
    t.github.outageAtByte = 150000;
    t.github.outageMs = 20000;
    t.github.outageStatus = status;
    CHECK(t.run() == OnlineUpdateError::NONE);
    CHECK(t.ota->snapshot().state == OtaState::COMMITTED && ota_host::begins == 1);
  }
  Install endless;
  endless.github.outageAtByte = 150000;
  endless.github.outageMs = ONLINE_UPDATE_DOWNLOAD_MS;
  endless.github.outageStatus = 503;
  CHECK(endless.run() == OnlineUpdateError::SERVER);
  CHECK(hostMillis < ONLINE_UPDATE_DOWNLOAD_MS);
  endless.expectUntouched();
  // An answer that won't change ends it without waiting.
  for (int status : {200, 403, 404}) {
    Install definite;
    definite.github.outageAtByte = 150000;
    definite.github.outageMs = 20000;
    definite.github.outageStatus = status;
    CHECK(definite.run() == (status == 404 ? OnlineUpdateError::CHANGED : OnlineUpdateError::SERVER));
    CHECK(hostMillis - definite.github.outageSinceMs < 1000);
    definite.expectUntouched();
  }
  Install cancelled;
  cancelled.github.outageAtByte = 150000;
  cancelled.github.outageMs = 20000;
  cancelled.github.whileWaiting = [&] { cancelled.github.stopped = OnlineUpdateError::CANCELLED; };
  CHECK(cancelled.run() == OnlineUpdateError::CANCELLED);
  CHECK(hostMillis - cancelled.github.outageSinceMs < 1000);
  cancelled.expectUntouched();
}

void testInstallStops() {
  // Every place a shot, a cancel or a lost connection can fall in.
  for (size_t at : {size_t(1), size_t(4096), size_t(70000), size_t(200000)}) {
    Install t;
    t.github.stopAtByte = at;
    CHECK(t.run() == OnlineUpdateError::BUSY);
    t.expectUntouched();
    t.github.stopAtByte = SIZE_MAX;
    t.github.stopped = OnlineUpdateError::NONE;
    CHECK(t.run() == OnlineUpdateError::NONE);
  }
  Install last;
  last.github.stopAtByte = last.github.answers[kStorage + "90.1.0"].body.size() + last.image.size();
  CHECK(last.run() == OnlineUpdateError::BUSY);
  last.expectUntouched();
  Install stalled;
  stalled.github.stallAtByte = 150000;
  CHECK(stalled.run() == OnlineUpdateError::NO_INTERNET);
  CHECK(hostMillis < ONLINE_UPDATE_DOWNLOAD_MS);
  stalled.expectUntouched();
  Install slow;  // Never stops arriving, and would take the whole evening.
  slow.github.readMs = 5000;
  CHECK(slow.run() == OnlineUpdateError::NO_INTERNET);
  slow.expectUntouched();
}

void testInstallRejectsAnotherImage() {
  const auto rejects = [](Install &t, OnlineUpdateError expected, bool erased) {
    CHECK(t.run() == expected);
    CHECK((ota_host::begins != 0) == erased);
    t.expectUntouched();
  };
  {
    Install t;
    t.github.answers[t.imageUrl].body += "x";
    rejects(t, OnlineUpdateError::BAD_FILE, false);
  }
  {
    Install t;
    t.github.answers[t.imageUrl].body.pop_back();
    rejects(t, OnlineUpdateError::BAD_FILE, false);
  }
  {
    Install t;
    t.github.answers[t.imageUrl].length = -1;
    rejects(t, OnlineUpdateError::BAD_FILE, false);
  }
  {
    Install t;
    t.github.answers[t.imageUrl] = {302, "", "http://evil.example/x-ota.bin", -2};
    rejects(t, OnlineUpdateError::BAD_FILE, false);
  }
  {
    Install t;
    t.github.answers.erase(kSite + "download/v90.1.0/" + t.build.file);
    rejects(t, OnlineUpdateError::CHANGED, false);
  }
  {
    Install t;
    t.github.answers[t.imageUrl].body[100000] ^= 1;
    rejects(t, OnlineUpdateError::BAD_FILE, true);
    CHECK(t.github.noted("! the update stopped at byte 327680: OTA_SHA256_MISMATCH"));
  }
  {
    Install t("90.1.0", "la-marzocco-linea-mini");  // Published under the wrong machine.
    rejects(t, OnlineUpdateError::BAD_FILE, true);
  }
  {
    // The permission of a file someone forced in never reaches an online update.
    Install t("90.1.0", "", 5 * OTA_TRANSFER_CHUNK_BYTES + 31, 1);
    t.overrideOnce();
    rejects(t, OnlineUpdateError::BAD_FILE, true);
    CHECK(t.github.noted(": DOWNGRADE"));
  }
  {
    Install t;
    t.build.build = "90.1.0+another";
    t.publish();
    rejects(t, OnlineUpdateError::BAD_FILE, true);
  }
  {
    Install t;
    t.build.imageSha256 = kDigest;  // The OTA service accepts it; the file doesn't.
    t.publish();
    rejects(t, OnlineUpdateError::BAD_FILE, true);
  }
  {
    Install t;
    t.build.size = "16000000";
    t.publish();
    t.github.answers[t.imageUrl].length = 16000000;
    rejects(t, OnlineUpdateError::BAD_FILE, false);
  }
}

void testInstallNeedsTheVersionTheyAccepted() {
  Install t("90.2.0");
  CHECK(t.run("90.1.0") == OnlineUpdateError::CHANGED);
  CHECK(offered(t.check) == "90.2.0" && ota_host::begins == 0);
  t.expectUntouched();
  t.github.finished(document({versioned("90.0.0")}, "90.0.0"), "90.0.0");  // Withdrawn.
  CHECK(t.run("90.2.0") == OnlineUpdateError::CHANGED && offered(t.check).empty());
}

void testInstallLeavesOtherUpdatesAlone() {
  const auto fileUpdate = [](Install &t) {
    OtaSessionIdentity other{};
    other.size = 65536;
    std::strcpy(other.sha256, kDigest.c_str());
    std::strcpy(other.arch, "n16r8");
    std::strcpy(other.hardware, "relay-x1");
    std::strcpy(other.machine, "la-marzocco-linea-micra");
    std::strcpy(other.version, FW_VERSION_STRING);
    std::strcpy(other.transferId, "from-a-file-0123456");
    return t.ota->createSession(other, hostMillis);
  };
  Install t;
  CHECK(fileUpdate(t) == OtaResult::OK);
  CHECK(t.run() == OnlineUpdateError::WAITING);
  CHECK(t.ota->snapshot().sessionActive);
  CHECK(std::string(t.ota->snapshot().session.transferId) == "from-a-file-0123456");
  // Someone discards this download while it waits, and starts a file.
  Install replaced;
  replaced.github.outageAtByte = 150000;
  replaced.github.outageMs = 5000;
  replaced.github.whileWaiting = [&] {
    CHECK(replaced.ota->discard() == OtaResult::OK && fileUpdate(replaced) == OtaResult::OK);
  };
  CHECK(replaced.run() != OnlineUpdateError::NONE);
  CHECK(std::string(replaced.ota->snapshot().session.transferId) == "from-a-file-0123456");
  // Until this firmware is confirmed the previous one must stay in its slot.
  Install pending;
  reset(ESP_OTA_IMG_PENDING_VERIFY);
  pending.ota = OtaHostTestAccess::fresh();
  CHECK(pending.run() == OnlineUpdateError::WAITING);
  CHECK(ota_host::begins == 0 && pending.ota->snapshot().pendingVerify);
  // Already committed: only the restart is missing.
  Install twice;
  CHECK(twice.run() == OnlineUpdateError::NONE);
  CHECK(twice.run() == OnlineUpdateError::WAITING);
  CHECK(twice.ota->snapshot().state == OtaState::COMMITTED);
  Install flash;
  ota_host::commitError = ESP_FAIL;
  CHECK(flash.run() == OnlineUpdateError::FAILED);
  flash.expectUntouched();
}

void testNightWait() {
  constexpr uint32_t hour = 3600, midnight = 20000U * 24U * hour;
  for (uint32_t minute = 0; minute < 24U * 60U; ++minute)
    for (uint32_t random : {0U, 1800U, 3599U, UINT32_MAX}) {
      const uint32_t local = midnight + minute * 60U;
      const uint32_t wait = onlineUpdateNightWaitMs(local, random) / 1000U;
      const uint32_t at = (local + wait) % (24U * hour);
      CHECK(at >= 2U * hour && at < 3U * hour);
      CHECK(wait >= hour && wait < 25U * hour);
    }
  CHECK(onlineUpdateNightWaitMs(midnight + 8U * hour, 600) == (18U * hour + 600U) * 1000U);
}

void testDailyCheck() {
  constexpr uint32_t night = 18U * 60U * 60U * 1000U;
  for (uint32_t start : {0U, UINT32_MAX - 1000U}) {
    OnlineUpdateSchedule schedule;
    schedule.begin(start, false);
    CHECK(!schedule.due(start + ONLINE_UPDATE_FIRST_CHECK_MS - 1));
    uint32_t now = start + ONLINE_UPDATE_FIRST_CHECK_MS;
    CHECK(schedule.due(now));
    schedule.done(now, false, night);
    CHECK(!schedule.due(now + ONLINE_UPDATE_RETRY_MS - 1) && schedule.due(now + ONLINE_UPDATE_RETRY_MS));
    now += ONLINE_UPDATE_RETRY_MS;
    schedule.done(now, false, night);  // A second failure waits for the night.
    CHECK(!schedule.due(now + night - 1) && schedule.due(now + night));
    schedule.done(now, true, night);
    CHECK(!schedule.due(now + night - 1) && schedule.due(now + night));
    // Due while the setting is off or without Wi-Fi: weeks later it still is.
    for (uint32_t days = 1; days < 60; ++days)
      CHECK(schedule.due(now + days * ONLINE_UPDATE_DAY_MS));
    schedule.begin(start, true);
    CHECK(!schedule.due(start + ONLINE_UPDATE_DAY_MS - 1));
  }
}

}  // namespace

int main() {
  testVersions();
  testAddresses();
  testOnlyThisMachine();
  testEveryFieldIsChecked();
  testNotesNeverStopAnUpdate();
  testTagsAreFoundAcrossPieces();
  testWhichVersionIsOffered();
  testOnlyBetasPublished();
  testCheckFailures();
  testBetaTroubleKeepsTheFinishedVersion();
  testInstall();
  testInstallSurvivesCuts();
  testInstallWaitsOutAnOutage();
  testInstallStops();
  testInstallRejectsAnotherImage();
  testInstallNeedsTheVersionTheyAccepted();
  testInstallLeavesOtherUpdatesAlone();
  testNightWait();
  testDailyCheck();
  std::cout << "online update tests passed\n";
}
