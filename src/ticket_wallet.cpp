// Prueft Bitcoin-Adressen samt Pruefsumme (bech32, bech32m, Base58Check) - ein Tippfehler hiesse: Gewinn weg.
#include <Arduino.h>
#include <mbedtls/sha256.h>
#include "ticket_web.h"

static bool bech32(String a) {
  String l = a; l.toLowerCase(); String u = a; u.toUpperCase();
  if (a != l && a != u) return false;
  if (!l.startsWith("bc1") || l.length() < 14 || l.length() > 74) return false;
  static const char Z[] = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";
  static const uint32_t G[] = {0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3};
  uint32_t c = 1;
  auto rein = [&](uint8_t v) { uint8_t t = c >> 25; c = (c & 0x1ffffff) << 5 ^ v; for (int i = 0; i < 5; i++) if (t >> i & 1) c ^= G[i]; };
  rein('b' >> 5); rein('c' >> 5); rein(0); rein('b' & 31); rein('c' & 31);
  int version = -1, n = l.length() - 3 - 1 - 6; uint32_t puf = 0; int bits = 0, bytes = 0;
  for (unsigned i = 3; i < l.length(); i++) {
    const char *p = strchr(Z, l[i]); if (!p) return false;
    uint8_t v = p - Z; rein(v);
    if (i == 3) version = v;
    else if ((int)i < 4 + n) { puf = (puf << 5 | v) & 0xFFFF; bits += 5; if (bits >= 8) { bits -= 8; bytes++; } }
  }
  if (bits >= 5 || (puf & ((1 << bits) - 1))) return false;
  if (version > 16 || bytes < 2 || bytes > 40) return false;
  if (version == 0) return c == 1 && (bytes == 20 || bytes == 32);
  return c == 0x2bc830a3 && (version != 1 || bytes == 32);
}

static bool base58(const String &a) {
  static const char Z[] = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
  if (a.length() < 26 || a.length() > 35 || (a[0] != '1' && a[0] != '3')) return false;
  uint8_t b[25] = {0};
  for (unsigned i = 0; i < a.length(); i++) {
    const char *p = strchr(Z, a[i]); if (!p) return false;
    int r = p - Z; for (int k = 24; k >= 0; k--) { r += 58 * b[k]; b[k] = r; r >>= 8; }
    if (r) return false;
  }
  unsigned einsen = 0, nullen = 0; while (einsen < a.length() && a[einsen] == '1') einsen++; while (nullen < 25 && !b[nullen]) nullen++;
  if (einsen != nullen || (b[0] != 0 && b[0] != 5)) return false;
  uint8_t h[32]; mbedtls_sha256_ret(b, 21, h, 0); mbedtls_sha256_ret(h, 32, h, 0);
  return memcmp(h, b + 21, 4) == 0;
}

bool ticketWalletOk(const String &w) { return bech32(w) || base58(w); }
