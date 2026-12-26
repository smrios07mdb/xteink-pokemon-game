#pragma once

// The least of the device's APIs that OtaUpdater.cpp needs to run on the host.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>

#define LOG_ERR(...) ((void)0)
#define LOG_INF(...) ((void)0)
#define LOG_DBG(...) ((void)0)

using esp_err_t = int;
inline constexpr esp_err_t ESP_OK = 0;
inline constexpr esp_err_t ESP_ERR_INVALID_ARG = 0x102;
inline const char* esp_err_to_name(esp_err_t) { return "fake"; }

struct Stream {};
struct EspFake {
  unsigned getFreeHeap() { return 100000; }
  unsigned getMaxAllocHeap() { return 100000; }
};
inline EspFake ESP;

template <class T>
std::unique_ptr<T> makeUniqueNoThrow(size_t count) {
  return std::unique_ptr<T>(new std::remove_extent_t<T>[count]());
}

// -- Wi-Fi power save --------------------------------------------------------
using wifi_ps_type_t = int;
inline constexpr wifi_ps_type_t WIFI_PS_NONE = 0;
inline constexpr wifi_ps_type_t WIFI_PS_MIN_MODEM = 1;
inline esp_err_t esp_wifi_get_ps(wifi_ps_type_t* mode) {
  *mode = WIFI_PS_MIN_MODEM;
  return ESP_OK;
}
inline esp_err_t esp_wifi_set_ps(wifi_ps_type_t) { return ESP_OK; }

// -- Release request: answers with releaseJson, in small pieces --------------
inline std::string releaseJson;

inline constexpr int HTTP_EVENT_ON_DATA = 5;
struct esp_http_client_event_t {
  int event_id;
  void* data;
  int data_len;
  void* user_data;
};
struct esp_http_client_config_t {
  const char* url;
  esp_err_t (*event_handler)(esp_http_client_event_t*);
  int buffer_size;
  int buffer_size_tx;
  void* user_data;
  esp_err_t (*crt_bundle_attach)(void*);
  bool keep_alive_enable;
};
using esp_http_client_handle_t = esp_http_client_config_t*;
inline esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t* config) {
  return new esp_http_client_config_t(*config);
}
inline esp_err_t esp_http_client_set_header(esp_http_client_handle_t, const char*, const char*) { return ESP_OK; }
inline esp_err_t esp_http_client_perform(esp_http_client_handle_t client) {
  constexpr size_t kPiece = 100;
  for (size_t at = 0; at < releaseJson.size(); at += kPiece) {
    std::string piece = releaseJson.substr(at, kPiece);
    esp_http_client_event_t event{HTTP_EVENT_ON_DATA, piece.data(), static_cast<int>(piece.size()), client->user_data};
    client->event_handler(&event);
  }
  return ESP_OK;
}
inline esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client) {
  delete client;
  return ESP_OK;
}

// -- Firmware slot -----------------------------------------------------------
struct esp_partition_t {
  size_t size;
};
inline const esp_partition_t spareSlot{6553600};
inline const esp_partition_t runningSlot{6553600};
inline const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t*) { return &spareSlot; }
inline const esp_partition_t* esp_ota_get_running_partition() { return &runningSlot; }

// -- SD card: one file, the staged download ----------------------------------
inline std::string stagedFirmware;

class HalFile {
 public:
  explicit operator bool() const { return true; }
  bool seek(size_t position) {
    at = position;
    return true;
  }
  size_t fileSize() const { return stagedFirmware.size(); }
  int read(void* out, size_t count) {
    std::memcpy(out, stagedFirmware.data() + at, count);
    at += count;
    return static_cast<int>(count);
  }
  void close() {}

 private:
  size_t at = 0;
};
struct StorageFake {
  bool ensureDirectoryExists(const char*) { return true; }
  bool remove(const char*) { return true; }
  bool openFileForRead(const char*, const char*, HalFile&) { return true; }
};
inline StorageFake Storage;

// -- SHA-256: not computed here, the test says what the file hashes to -------
inline uint8_t stagedDigest[32];
struct mbedtls_sha256_context {};
inline void mbedtls_sha256_init(mbedtls_sha256_context*) {}
inline int mbedtls_sha256_starts(mbedtls_sha256_context*, int) { return 0; }
inline int mbedtls_sha256_update(mbedtls_sha256_context*, const uint8_t*, size_t) { return 0; }
inline int mbedtls_sha256_finish(mbedtls_sha256_context*, uint8_t* out) {
  std::memcpy(out, stagedDigest, sizeof(stagedDigest));
  return 0;
}
inline void mbedtls_sha256_free(mbedtls_sha256_context*) {}
