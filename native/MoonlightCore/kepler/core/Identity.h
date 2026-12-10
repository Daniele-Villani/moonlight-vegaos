#pragma once

#include <mbedtls/md.h>
#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>

#include <cstdint>
#include <string>
#include <vector>

namespace moonlight {

// Process-wide random generator. Mbed TLS is built without its own
// threading support, so every use goes through a lock here; pass
// randomCallback wherever Mbed TLS asks for an f_rng (with a null context).
int randomCallback(void* unused, unsigned char* data, std::size_t size);
void randomBytes(std::uint8_t* data, std::size_t size);

// Where the app keeps its files: the first writable directory among
// $XDG_DATA_HOME, $HOME and /data, with "moonlight-vegaos" appended.
const std::string& dataDirectory();

// This client's identity towards hosts: an RSA key and a self-signed
// certificate, made on first use and kept in the data directory. Hosts
// remember the certificate when paired.
class Identity {
 public:
  // Loads the identity, creating and saving it the first time.
  static const Identity& get();

  const std::string& certificatePem() const { return certPem_; }
  // The certificate's signature bytes; pairing hashes them.
  std::vector<std::uint8_t> certificateSignature() const;

  // Signs data with the private key (RSA PKCS#1 v1.5).
  std::vector<std::uint8_t> sign(const std::vector<std::uint8_t>& data,
                                 mbedtls_md_type_t hash) const;

  mbedtls_x509_crt* certificate() const { return &cert_; }
  mbedtls_pk_context* privateKey() const { return &key_; }

  ~Identity();
  Identity(const Identity&) = delete;
  Identity& operator=(const Identity&) = delete;

 private:
  Identity();
  void create();

  std::string certPem_;
  std::string keyPem_;
  mutable mbedtls_x509_crt cert_;
  mutable mbedtls_pk_context key_;
};

// Pinned host certificates, by the host's unique id.
std::string loadServerCertificate(const std::string& hostUuid);
void saveServerCertificate(const std::string& hostUuid, const std::string& pem);
void forgetServerCertificate(const std::string& hostUuid);

}  // namespace moonlight
