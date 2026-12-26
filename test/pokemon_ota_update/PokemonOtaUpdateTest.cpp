// Runs the reader's own update check on a release as "Publish extras build" makes it: which versions it
// takes for newer, which file it picks, and where the expected SHA-256 comes from.

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "AppVersion.h"
#include "FirmwareFlasher.h"
#include "OtaUpdater.h"
#include "TestPlatform.h"
#include "network/HttpDownloader.h"

namespace {

std::string runningVersion;
int flashCount = 0;
std::string downloadedUrl;
HttpDownloader::Transport downloadTransport;

constexpr char kFirmware[] = "firmware bytes";
constexpr char kAssetUrl[] = "https://github.com/example/repo/releases/download/";

// The fields the updater reads, in the order GitHub's releases API sends them.
std::string asset(const std::string& tag, const std::string& name, const std::string& digest, size_t size) {
  return R"({"url":"https://api.github.com/assets/1","id":1,"name":")" + name +
         R"(","label":"","uploader":{"login":"github-actions[bot]","id":2},"content_type":"application/octet-stream",)" +
         R"("state":"uploaded","size":)" + std::to_string(size) + R"(,"digest":)" + digest +
         R"(,"download_count":0,"browser_download_url":")" + kAssetUrl + tag + "/" + name + R"("})";
}

std::string quotedDigest(char hexDigit) { return "\"sha256:" + std::string(64, hexDigit) + "\""; }

std::string release(const std::string& tag, const std::string& firmwareDigest = quotedDigest('a')) {
  return R"({"url":"https://api.github.com/releases/1","author":{"login":"github-actions[bot]"},"tag_name":")" + tag +
         R"(","name":")" + tag + R"(","draft":false,"prerelease":false,"assets":[)" +
         asset(tag, "firmware-x4-pro.bin", firmwareDigest, std::strlen(kFirmware)) + "," +
         asset(tag, "SHA256SUMS.txt", quotedDigest('b'), 86) +
         R"(],"body":"## Changes\n\n- fix: a \"quoted\" title for Pokémon (#1)\n"})";
}

bool offers(const std::string& tag, const std::string& running) {
  runningVersion = running;
  releaseJson = release(tag);
  OtaUpdater updater;
  EXPECT_EQ(updater.checkForUpdate(), OtaUpdater::OK);
  EXPECT_EQ(updater.getLatestVersion(), tag);
  return updater.isUpdateNewer();
}

OtaUpdater::OtaUpdaterError install(const std::string& firmwareDigest) {
  runningVersion = "2.1.0.1";
  releaseJson = release("v2.1.0.2", firmwareDigest);
  std::memset(stagedDigest, 0xaa, sizeof(stagedDigest));
  flashCount = 0;
  downloadedUrl.clear();
  OtaUpdater updater;
  EXPECT_EQ(updater.checkForUpdate(), OtaUpdater::OK);
  return updater.installUpdate();
}

TEST(PokemonOtaUpdate, FirstReleaseIsNewerThanTheBuildOnTheReader) {
  EXPECT_TRUE(offers("v2.1.0.1", "2.1.0-dev+extras"));
}

TEST(PokemonOtaUpdate, EachReleaseIsNewerThanTheOneBefore) {
  EXPECT_TRUE(offers("v2.1.0.2", "2.1.0.1"));
  EXPECT_TRUE(offers("v2.1.0.10", "2.1.0.9"));  // by number, not by letter
}

TEST(PokemonOtaUpdate, SameOrOlderReleaseIsNotOffered) {
  EXPECT_FALSE(offers("v2.1.0.1", "2.1.0.1"));
  EXPECT_FALSE(offers("v2.1.0.1", "2.1.0.2"));
}

TEST(PokemonOtaUpdate, FlashesTheX4ProFileWhenItsDigestMatches) {
  EXPECT_EQ(install(quotedDigest('a')), OtaUpdater::OK);
  EXPECT_EQ(downloadedUrl, std::string(kAssetUrl) + "v2.1.0.2/firmware-x4-pro.bin");
  // The updater uses this transport only when the release gave it a SHA-256.
  EXPECT_EQ(downloadTransport, HttpDownloader::Transport::WOLFSSL);
  EXPECT_EQ(flashCount, 1);
}

TEST(PokemonOtaUpdate, NeverFlashesAFileWithAnotherDigest) {
  EXPECT_EQ(install(quotedDigest('c')), OtaUpdater::HASH_MISMATCH_ERROR);
  EXPECT_EQ(flashCount, 0);
}

// Why the workflow checks the digest before it publishes: without one, the reader does not check the hash.
TEST(PokemonOtaUpdate, AReleaseWithoutADigestSkipsTheHashCheck) {
  EXPECT_EQ(install("null"), OtaUpdater::OK);
  EXPECT_EQ(downloadTransport, HttpDownloader::Transport::ESP_HTTP);
}

}  // namespace

// -- What OtaUpdater.cpp calls outside its own file --------------------------

const char* AppVersion::version() { return runningVersion.c_str(); }
const char* AppVersion::userAgent() { return "test"; }

extern "C" esp_err_t esp_crt_bundle_attach(void*) { return ESP_OK; }

HttpDownloader::DownloadError HttpDownloader::downloadToFile(const std::string& url, const std::string&,
                                                             ProgressCallback, bool*, const std::string&,
                                                             const std::string&, DownloadOptions options) {
  downloadedUrl = url;
  downloadTransport = options.transport;
  stagedFirmware = kFirmware;
  return OK;
}

namespace firmware_flash {
Result validateOpenImageFile(HalFile&, size_t) { return Result::OK; }
Result flashValidatedFile(HalFile&, ProgressCb, void*) {
  ++flashCount;
  return Result::OK;
}
const char* resultName(Result) { return "fake"; }
}  // namespace firmware_flash
