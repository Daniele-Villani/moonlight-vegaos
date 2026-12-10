#include "core/Identity.h"

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/rsa.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace moonlight {

namespace {

std::mutex gRandomMutex;

struct RandomState {
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context drbg;

  RandomState() {
    // TLS in Mbed TLS 3.6 also relies on PSA crypto being initialised.
    psa_crypto_init();
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);
    static const char kPersonal[] = "moonlight-vegaos";
    const int result = mbedtls_ctr_drbg_seed(
        &drbg, mbedtls_entropy_func, &entropy,
        reinterpret_cast<const unsigned char*>(kPersonal), sizeof(kPersonal) - 1);
    if (result != 0) throw std::runtime_error("random generator failed to start");
  }
};

RandomState& randomState() {
  static RandomState state;
  return state;
}

std::string mbedError(const char* what, int code) {
  char buffer[160];
  mbedtls_strerror(code, buffer, sizeof(buffer));
  return std::string(what) + ": " + buffer;
}

bool isWritableDirectory(const std::string& path) {
  if (path.empty()) return false;
  ::mkdir(path.c_str(), 0700);
  struct stat info {};
  return ::stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode) &&
         ::access(path.c_str(), W_OK) == 0;
}

std::string readFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return {};
  std::ostringstream content;
  content << file.rdbuf();
  return content.str();
}

// Writes via a temporary file so a crash never leaves half a file.
void writeFile(const std::string& path, const std::string& content) {
  const auto temporary = path + ".tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (!file) throw std::runtime_error("cannot write " + temporary);
    file << content;
    if (!file.flush()) throw std::runtime_error("cannot write " + temporary);
  }
  ::chmod(temporary.c_str(), 0600);
  if (std::rename(temporary.c_str(), path.c_str()) != 0) {
    throw std::runtime_error("cannot save " + path);
  }
}

std::string serverCertPath(const std::string& hostUuid) {
  std::string safe;
  for (const char c : hostUuid) {
    if (std::isalnum(static_cast<unsigned char>(c)) || c == '-') safe.push_back(c);
  }
  if (safe.empty()) throw std::runtime_error("host has no usable id");
  const auto directory = dataDirectory() + "/hosts";
  ::mkdir(directory.c_str(), 0700);
  return directory + "/" + safe + ".pem";
}

}  // namespace

int randomCallback(void*, unsigned char* data, std::size_t size) {
  std::lock_guard<std::mutex> lock(gRandomMutex);
  return mbedtls_ctr_drbg_random(&randomState().drbg, data, size);
}

void randomBytes(std::uint8_t* data, std::size_t size) {
  if (randomCallback(nullptr, data, size) != 0) {
    throw std::runtime_error("random generator failed");
  }
}

const std::string& dataDirectory() {
  static const std::string directory = [] {
    std::vector<std::string> bases;
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) bases.emplace_back(xdg);
    if (const char* home = std::getenv("HOME"); home && *home && std::strcmp(home, "/") != 0) {
      bases.emplace_back(home);
    }
    bases.emplace_back("/data");
    for (const auto& base : bases) {
      const auto candidate = base + "/moonlight-vegaos";
      if (isWritableDirectory(candidate)) return candidate;
    }
    throw std::runtime_error("no writable storage for pairing keys");
  }();
  return directory;
}

const Identity& Identity::get() {
  static const Identity identity;
  return identity;
}

Identity::Identity() {
  mbedtls_x509_crt_init(&cert_);
  mbedtls_pk_init(&key_);
  const auto certPath = dataDirectory() + "/client-cert.pem";
  const auto keyPath = dataDirectory() + "/client-key.pem";
  certPem_ = readFile(certPath);
  keyPem_ = readFile(keyPath);
  bool loaded = false;
  if (!certPem_.empty() && !keyPem_.empty()) {
    loaded =
        mbedtls_x509_crt_parse(&cert_, reinterpret_cast<const unsigned char*>(certPem_.c_str()),
                               certPem_.size() + 1) == 0 &&
        mbedtls_pk_parse_key(&key_, reinterpret_cast<const unsigned char*>(keyPem_.c_str()),
                             keyPem_.size() + 1, nullptr, 0, randomCallback, nullptr) == 0;
  }
  if (!loaded) {
    mbedtls_x509_crt_free(&cert_);
    mbedtls_pk_free(&key_);
    mbedtls_x509_crt_init(&cert_);
    mbedtls_pk_init(&key_);
    create();
    writeFile(keyPath, keyPem_);
    writeFile(certPath, certPem_);
  }
}

Identity::~Identity() {
  mbedtls_x509_crt_free(&cert_);
  mbedtls_pk_free(&key_);
}

void Identity::create() {
  int result = mbedtls_pk_setup(&key_, mbedtls_pk_info_from_type(MBEDTLS_PK_RSA));
  if (result != 0) throw std::runtime_error(mbedError("key setup failed", result));
  result = mbedtls_rsa_gen_key(mbedtls_pk_rsa(key_), randomCallback, nullptr, 2048, 65537);
  if (result != 0) throw std::runtime_error(mbedError("key generation failed", result));

  mbedtls_x509write_cert writer;
  mbedtls_x509write_crt_init(&writer);
  struct Cleanup {
    mbedtls_x509write_cert* writer;
    ~Cleanup() { mbedtls_x509write_crt_free(writer); }
  } cleanup{&writer};
  mbedtls_x509write_crt_set_version(&writer, MBEDTLS_X509_CRT_VERSION_3);
  mbedtls_x509write_crt_set_md_alg(&writer, MBEDTLS_MD_SHA256);
  mbedtls_x509write_crt_set_subject_key(&writer, &key_);
  mbedtls_x509write_crt_set_issuer_key(&writer, &key_);
  // GameStream hosts expect this subject from clients.
  mbedtls_x509write_crt_set_subject_name(&writer, "CN=NVIDIA GameStream Client");
  mbedtls_x509write_crt_set_issuer_name(&writer, "CN=NVIDIA GameStream Client");
  std::uint8_t serial[8];
  randomBytes(serial, sizeof(serial));
  serial[0] &= 0x7f;  // Keep it positive.
  mbedtls_x509write_crt_set_serial_raw(&writer, serial, sizeof(serial));
  mbedtls_x509write_crt_set_validity(&writer, "20260101000000", "20460101000000");

  std::vector<unsigned char> pem(8192);
  result = mbedtls_x509write_crt_pem(&writer, pem.data(), pem.size(), randomCallback, nullptr);
  if (result != 0) throw std::runtime_error(mbedError("certificate creation failed", result));
  certPem_ = reinterpret_cast<const char*>(pem.data());

  std::fill(pem.begin(), pem.end(), 0);
  result = mbedtls_pk_write_key_pem(&key_, pem.data(), pem.size());
  if (result != 0) throw std::runtime_error(mbedError("key export failed", result));
  keyPem_ = reinterpret_cast<const char*>(pem.data());

  result = mbedtls_x509_crt_parse(&cert_, reinterpret_cast<const unsigned char*>(certPem_.c_str()),
                                  certPem_.size() + 1);
  if (result != 0) throw std::runtime_error(mbedError("certificate unreadable", result));
}

std::vector<std::uint8_t> Identity::certificateSignature() const {
  return std::vector<std::uint8_t>(cert_.MBEDTLS_PRIVATE(sig).p, cert_.MBEDTLS_PRIVATE(sig).p + cert_.MBEDTLS_PRIVATE(sig).len);
}

std::vector<std::uint8_t> Identity::sign(const std::vector<std::uint8_t>& data,
                                         mbedtls_md_type_t hash) const {
  const auto* info = mbedtls_md_info_from_type(hash);
  std::uint8_t digest[MBEDTLS_MD_MAX_SIZE];
  mbedtls_md(info, data.data(), data.size(), digest);
  std::vector<std::uint8_t> signature(MBEDTLS_PK_SIGNATURE_MAX_SIZE);
  std::size_t length = 0;
  const int result = mbedtls_pk_sign(&key_, hash, digest, mbedtls_md_get_size(info),
                                     signature.data(), signature.size(), &length,
                                     randomCallback, nullptr);
  if (result != 0) throw std::runtime_error(mbedError("signing failed", result));
  signature.resize(length);
  return signature;
}

std::string loadServerCertificate(const std::string& hostUuid) {
  return readFile(serverCertPath(hostUuid));
}

void saveServerCertificate(const std::string& hostUuid, const std::string& pem) {
  writeFile(serverCertPath(hostUuid), pem);
}

void forgetServerCertificate(const std::string& hostUuid) {
  std::remove(serverCertPath(hostUuid).c_str());
}

}  // namespace moonlight
