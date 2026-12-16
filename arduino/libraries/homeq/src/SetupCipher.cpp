#include "SetupCipher.h"
#include <base64.h>
#include <libb64/cdecode.h>
#ifdef ESP8266
#include <bearssl/bearssl.h>
#else
#include <mbedtls/ecdh.h>
#include <mbedtls/gcm.h>
#include <mbedtls/md.h>
#include <esp_random.h>
#endif

namespace {
const char* keyLabel = "homeq-ble-v1";
const size_t keySize = 32;
const size_t nonceSize = 12;
const size_t tagSize = 16;
const size_t maxRequest = 2048;

bool ready = false;
uint8_t publicBytes[keySize];
#ifdef ESP8266
uint8_t privateBytes[keySize];
const br_ec_impl* curve = &br_ec_c25519_m15;
#else
mbedtls_ecp_group group;
mbedtls_mpi privateKey;
mbedtls_ecp_point publicPoint;
#endif

void fillRandom(uint8_t* out, size_t length) {
#ifdef ESP8266
  ESP.random(out, length);
#else
  esp_fill_random(out, length);
#endif
}

#ifndef ESP8266
int randomBytes(void*, unsigned char* out, size_t length) {
  fillRandom(out, length);
  return 0;
}
#endif

bool createKey() {
#ifdef ESP8266
  fillRandom(privateBytes, keySize);
  return curve->mulgen(publicBytes, privateBytes, keySize, BR_EC_curve25519) == keySize;
#else
  mbedtls_ecp_group_init(&group);
  mbedtls_mpi_init(&privateKey);
  mbedtls_ecp_point_init(&publicPoint);
  size_t written = 0;
  return mbedtls_ecp_group_load(&group, MBEDTLS_ECP_DP_CURVE25519) == 0 &&
         mbedtls_ecdh_gen_public(&group, &privateKey, &publicPoint, randomBytes, nullptr) == 0 &&
         mbedtls_ecp_point_write_binary(&group, &publicPoint, MBEDTLS_ECP_PF_UNCOMPRESSED, &written, publicBytes,
                                        keySize) == 0 &&
         written == keySize;
#endif
}

void dropKey() {
#ifdef ESP8266
  memset(privateBytes, 0, sizeof(privateBytes));
#else
  mbedtls_mpi_free(&privateKey);
  mbedtls_ecp_point_free(&publicPoint);
  mbedtls_ecp_group_free(&group);
#endif
}

bool sharedSecret(const uint8_t* peerKey, uint8_t* secret) {
#ifdef ESP8266
  memcpy(secret, peerKey, keySize);
  return curve->mul(secret, keySize, privateBytes, keySize, BR_EC_curve25519) == 1;
#else
  mbedtls_ecp_point peer;
  mbedtls_mpi shared;
  mbedtls_ecp_point_init(&peer);
  mbedtls_mpi_init(&shared);
  bool ok = mbedtls_ecp_point_read_binary(&group, &peer, peerKey, keySize) == 0 &&
            mbedtls_ecdh_compute_shared(&group, &shared, &peer, &privateKey, randomBytes, nullptr) == 0 &&
            mbedtls_mpi_write_binary_le(&shared, secret, keySize) == 0;
  mbedtls_ecp_point_free(&peer);
  mbedtls_mpi_free(&shared);
  return ok;
#endif
}

bool hashKey(const uint8_t* secret, uint8_t* key) {
#ifdef ESP8266
  br_sha256_context sha;
  br_sha256_init(&sha);
  br_sha256_update(&sha, keyLabel, strlen(keyLabel));
  br_sha256_update(&sha, secret, keySize);
  br_sha256_out(&sha, key);
  return true;
#else
  mbedtls_md_context_t md;
  mbedtls_md_init(&md);
  bool ok = mbedtls_md_setup(&md, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 0) == 0 &&
            mbedtls_md_starts(&md) == 0 &&
            mbedtls_md_update(&md, (const unsigned char*)keyLabel, strlen(keyLabel)) == 0 &&
            mbedtls_md_update(&md, secret, keySize) == 0 && mbedtls_md_finish(&md, key) == 0;
  mbedtls_md_free(&md);
  return ok;
#endif
}

bool deriveKey(const uint8_t* peerKey, uint8_t* key) {
  uint8_t secret[keySize];
  bool ok = sharedSecret(peerKey, secret) && hashKey(secret, key);
  memset(secret, 0, sizeof(secret));
  return ok;
}

bool crypt(bool encrypt, const uint8_t* key, const uint8_t* nonce, const uint8_t* input, size_t length,
           uint8_t* output, uint8_t* tag) {
#ifdef ESP8266
  br_aes_ct_ctr_keys aes;
  br_aes_ct_ctr_init(&aes, key, keySize);
  br_gcm_context gcm;
  br_gcm_init(&gcm, &aes.vtable, br_ghash_ctmul32);
  br_gcm_reset(&gcm, nonce, nonceSize);
  br_gcm_flip(&gcm);
  memmove(output, input, length);
  br_gcm_run(&gcm, encrypt ? 1 : 0, output, length);
  if (encrypt) {
    br_gcm_get_tag(&gcm, tag);
    return true;
  }
  if (br_gcm_check_tag(&gcm, tag)) return true;
  memset(output, 0, length);
  return false;
#else
  mbedtls_gcm_context gcm;
  mbedtls_gcm_init(&gcm);
  bool ok = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, keySize * 8) == 0;
  if (ok && encrypt) {
    ok = mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, length, nonce, nonceSize, nullptr, 0, input, output,
                                   tagSize, tag) == 0;
  } else if (ok) {
    ok = mbedtls_gcm_auth_decrypt(&gcm, length, nonce, nonceSize, nullptr, 0, tag, tagSize, input, output) == 0;
  }
  mbedtls_gcm_free(&gcm);
  return ok;
#endif
}

bool fromBase64(const String& text, uint8_t* out, size_t capacity, size_t& length) {
  if (base64_decode_expected_len(text.length()) > capacity) return false;
  length = base64_decode_chars(text.c_str(), text.length(), (char*)out);
  return true;
}

String failure(const char* reason) {
  Serial.println(String("setup: ") + reason);
  return String("{\"error\":\"") + reason + "\"}";
}
}

bool SetupCipher::begin() {
  if (ready) return true;
  ready = createKey();
  if (!ready) {
    dropKey();
    Serial.println("setup: could not create a key");
  }
  return ready;
}

String SetupCipher::publicKey() {
  return ready ? base64::encode(publicBytes, keySize) : "";
}

String SetupCipher::handle(const String& text, CallbackFunction callback) {
  if (!ready) return failure("no key");
  if (text.length() > maxRequest) return failure("too large");
  StaticJsonDocument<maxRequest + 256> envelope;
  if (deserializeJson(envelope, text)) return failure("bad request");
  uint8_t peerKey[keySize + 4];
  uint8_t nonce[nonceSize + 4];
  size_t peerLength = 0;
  size_t nonceLength = 0;
  if (!fromBase64(envelope["key"] | "", peerKey, sizeof(peerKey), peerLength) || peerLength != keySize ||
      !fromBase64(envelope["nonce"] | "", nonce, sizeof(nonce), nonceLength) || nonceLength != nonceSize) {
    return failure("bad key");
  }
  String data = envelope["data"] | "";
  envelope.clear();
  size_t capacity = base64_decode_expected_len(data.length()) + 1;
  uint8_t* sealed = new uint8_t[capacity];
  size_t sealedLength = 0;
  if (!fromBase64(data, sealed, capacity, sealedLength) || sealedLength <= tagSize) {
    delete[] sealed;
    return failure("bad data");
  }
  uint8_t key[keySize];
  size_t plainLength = sealedLength - tagSize;
  uint8_t* plain = new uint8_t[plainLength + 1];
  bool opened = deriveKey(peerKey, key) &&
                crypt(false, key, nonce, sealed, plainLength, plain, sealed + plainLength);
  delete[] sealed;
  if (!opened) {
    delete[] plain;
    memset(key, 0, sizeof(key));
    return failure("cannot decrypt");
  }
  plain[plainLength] = 0;
  StaticJsonDocument<1024> doc;
  DeserializationError error = deserializeJson(doc, (const char*)plain, plainLength);
  memset(plain, 0, plainLength);
  delete[] plain;
  if (error) {
    memset(key, 0, sizeof(key));
    return failure("bad setup");
  }
  callback(doc);
  String reply;
  serializeJson(doc, reply);
  uint8_t replyNonce[nonceSize];
  fillRandom(replyNonce, nonceSize);
  uint8_t* out = new uint8_t[reply.length() + tagSize];
  bool sealedReply = crypt(true, key, replyNonce, (const uint8_t*)reply.c_str(), reply.length(), out,
                           out + reply.length());
  memset(key, 0, sizeof(key));
  String result = sealedReply
      ? String("{\"nonce\":\"") + base64::encode(replyNonce, nonceSize) + "\",\"data\":\"" +
        base64::encode(out, reply.length() + tagSize) + "\"}"
      : failure("cannot encrypt");
  delete[] out;
  return result;
}

void SetupCipher::end() {
  if (!ready) return;
  ready = false;
  dropKey();
  memset(publicBytes, 0, sizeof(publicBytes));
}
