#include "core/Pairing.h"

#include "core/Http.h"
#include "core/Identity.h"
#include "core/Xml.h"

#include <mbedtls/aes.h>
#include <mbedtls/md.h>
#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>

#include <cstring>
#include <stdexcept>
#include <vector>

namespace moonlight {

namespace {

using Bytes = std::vector<std::uint8_t>;

// How long to wait for the user to type the PIN into the host.
constexpr int kPinEntryTimeoutMs = 3 * 60 * 1000;
constexpr int kStepTimeoutMs = 10000;

Bytes concat(std::initializer_list<const Bytes*> parts) {
  Bytes joined;
  for (const auto* part : parts) joined.insert(joined.end(), part->begin(), part->end());
  return joined;
}

Bytes randomBlock(std::size_t size) {
  Bytes bytes(size);
  randomBytes(bytes.data(), bytes.size());
  return bytes;
}

class Hasher {
 public:
  // Hosts from GFE 3.x on (server version 7+, including Sunshine) use
  // SHA-256; older ones SHA-1.
  explicit Hasher(int serverMajorVersion)
      : type_(serverMajorVersion >= 7 ? MBEDTLS_MD_SHA256 : MBEDTLS_MD_SHA1) {}

  Bytes operator()(const Bytes& data) const {
    const auto* info = mbedtls_md_info_from_type(type_);
    Bytes digest(mbedtls_md_get_size(info));
    mbedtls_md(info, data.data(), data.size(), digest.data());
    return digest;
  }

  std::size_t size() const { return mbedtls_md_get_size(mbedtls_md_info_from_type(type_)); }
  mbedtls_md_type_t type() const { return type_; }

 private:
  mbedtls_md_type_t type_;
};

// AES-128 in ECB mode, as the protocol uses it; data is padded with zeros
// to whole blocks.
Bytes aesEcb(const Bytes& key, const Bytes& data, bool encrypt) {
  mbedtls_aes_context aes;
  mbedtls_aes_init(&aes);
  if (encrypt) {
    mbedtls_aes_setkey_enc(&aes, key.data(), 128);
  } else {
    mbedtls_aes_setkey_dec(&aes, key.data(), 128);
  }
  Bytes padded = data;
  padded.resize((data.size() + 15) / 16 * 16, 0);
  Bytes out(padded.size());
  for (std::size_t at = 0; at < padded.size(); at += 16) {
    mbedtls_aes_crypt_ecb(&aes, encrypt ? MBEDTLS_AES_ENCRYPT : MBEDTLS_AES_DECRYPT,
                          padded.data() + at, out.data() + at);
  }
  mbedtls_aes_free(&aes);
  return out;
}

class ServerCertificate {
 public:
  explicit ServerCertificate(const std::string& pem) : pem_(pem) {
    mbedtls_x509_crt_init(&cert_);
    if (mbedtls_x509_crt_parse(&cert_, reinterpret_cast<const unsigned char*>(pem.c_str()),
                               pem.size() + 1) != 0) {
      mbedtls_x509_crt_free(&cert_);
      throw std::runtime_error("the host sent an unreadable certificate");
    }
  }
  ~ServerCertificate() { mbedtls_x509_crt_free(&cert_); }
  ServerCertificate(const ServerCertificate&) = delete;
  ServerCertificate& operator=(const ServerCertificate&) = delete;

  Bytes signature() const { return Bytes(cert_.MBEDTLS_PRIVATE(sig).p, cert_.MBEDTLS_PRIVATE(sig).p + cert_.MBEDTLS_PRIVATE(sig).len); }

  bool verify(const Bytes& data, const Bytes& signature, const Hasher& hash) const {
    const auto digest = hash(data);
    return mbedtls_pk_verify(&cert_.pk, hash.type(), digest.data(), digest.size(),
                             signature.data(), signature.size()) == 0;
  }

  const std::string& pem() const { return pem_; }

 private:
  std::string pem_;
  mutable mbedtls_x509_crt cert_;
};

}  // namespace

std::string makePin() {
  std::uint8_t bytes[4];
  randomBytes(bytes, sizeof(bytes));
  const std::uint32_t value =
      (static_cast<std::uint32_t>(bytes[0]) << 24 | static_cast<std::uint32_t>(bytes[1]) << 16 |
       static_cast<std::uint32_t>(bytes[2]) << 8 | bytes[3]) % 10000;
  char pin[5];
  std::snprintf(pin, sizeof(pin), "%04u", value);
  return pin;
}

void pairWithHost(HostApi& api, const HostInfo& host, const std::string& pin) {
  const auto& identity = Identity::get();
  const Hasher hash(host.majorVersion());
  const std::string pairQuery = "/pair?" + HostApi::clientQuery() + "&devicename=roth&updateState=1";

  const auto step = [&](const std::string& parameters, int timeoutMs) {
    const auto response =
        httpGet(api.address(), api.httpPort(), pairQuery + parameters, nullptr, timeoutMs);
    if (response.status != 200) {
      throw std::runtime_error("host answered with HTTP " + std::to_string(response.status));
    }
    const auto xml = response.text();
    xml::checkStatus(xml);
    if (xml::textOr(xml, "paired", "0") != "1") {
      throw std::runtime_error("pairing was refused by the host");
    }
    return xml;
  };

  // Any failure past the first step leaves a half-made pairing on the host;
  // remove it so the next attempt starts clean.
  bool started = false;
  try {
    // 1. Send our certificate and a salt; the host waits for the PIN to be
    //    entered and answers with its certificate.
    const auto salt = randomBlock(16);
    Bytes saltedPin = salt;
    saltedPin.insert(saltedPin.end(), pin.begin(), pin.end());
    Bytes aesKey = hash(saltedPin);
    aesKey.resize(16);

    auto xml = step("&phrase=getservercert&salt=" + toHex(salt) +
                        "&clientcert=" + toHex(identity.certificatePem()),
                    kPinEntryTimeoutMs);
    started = true;
    const auto certHex = xml::textOr(xml, "plaincert", "");
    if (certHex.empty()) {
      throw std::runtime_error("the host is already pairing with another device; try again");
    }
    const auto certBytes = fromHex(certHex);
    const ServerCertificate server(std::string(certBytes.begin(), certBytes.end()));

    // 2. Our challenge, encrypted with the PIN-derived key.
    const auto clientChallenge = randomBlock(16);
    xml = step("&clientchallenge=" + toHex(aesEcb(aesKey, clientChallenge, true)),
               kStepTimeoutMs);
    const auto challengeResponse =
        aesEcb(aesKey, fromHex(xml::textOr(xml, "challengeresponse", "")), false);
    if (challengeResponse.size() < hash.size() + 16) {
      throw std::runtime_error("the host sent a malformed pairing reply");
    }
    const Bytes serverResponseHash(challengeResponse.begin(),
                                   challengeResponse.begin() + static_cast<long>(hash.size()));
    const Bytes serverChallenge(challengeResponse.begin() + static_cast<long>(hash.size()),
                                challengeResponse.begin() + static_cast<long>(hash.size()) + 16);

    // 3. Answer the host's challenge, binding it to our certificate and a
    //    secret revealed later.
    const auto clientSecret = randomBlock(16);
    const auto clientSignature = identity.certificateSignature();
    const auto answer = hash(concat({&serverChallenge, &clientSignature, &clientSecret}));
    xml = step("&serverchallengeresp=" + toHex(aesEcb(aesKey, answer, true)), kStepTimeoutMs);
    const auto pairingSecret = fromHex(xml::textOr(xml, "pairingsecret", ""));
    if (pairingSecret.size() <= 16) {
      throw std::runtime_error("the host sent a malformed pairing reply");
    }
    const Bytes serverSecret(pairingSecret.begin(), pairingSecret.begin() + 16);
    const Bytes serverSecretSignature(pairingSecret.begin() + 16, pairingSecret.end());

    // The host's secret must be signed by its certificate's key...
    if (!server.verify(serverSecret, serverSecretSignature, hash)) {
      throw std::runtime_error(
          "the host's identity could not be verified; someone may be intercepting the connection");
    }
    // ...and its answer to our challenge proves it was given the same PIN.
    const auto serverSignature = server.signature();
    const auto expected = hash(concat({&clientChallenge, &serverSignature, &serverSecret}));
    if (expected != serverResponseHash) {
      throw std::runtime_error("wrong PIN: check the number typed on the host and try again");
    }

    // 4. Reveal our secret, signed with our key.
    auto clientPairingSecret = clientSecret;
    const auto secretSignature = identity.sign(clientSecret, hash.type());
    clientPairingSecret.insert(clientPairingSecret.end(), secretSignature.begin(),
                               secretSignature.end());
    step("&clientpairingsecret=" + toHex(clientPairingSecret), kStepTimeoutMs);

    // 5. Confirm over HTTPS that the host now trusts our certificate.
    saveServerCertificate(host.uuid, server.pem());
    TlsCredentials tls;
    tls.identity = &identity;
    tls.pinnedServerCertPem = server.pem();
    const auto confirm = httpGet(api.address(), host.httpsPort,
                                 "/pair?" + HostApi::clientQuery() +
                                     "&devicename=roth&updateState=1&phrase=pairchallenge",
                                 &tls, kStepTimeoutMs);
    const auto confirmXml = confirm.text();
    if (confirm.status != 200 || xml::textOr(confirmXml, "paired", "0") != "1") {
      forgetServerCertificate(host.uuid);
      throw std::runtime_error("the host did not confirm the pairing");
    }
  } catch (...) {
    if (started) {
      try {
        httpGet(api.address(), api.httpPort(), "/unpair?" + HostApi::clientQuery(), nullptr,
                kStepTimeoutMs);
      } catch (...) {
      }
    }
    throw;
  }
}

}  // namespace moonlight
