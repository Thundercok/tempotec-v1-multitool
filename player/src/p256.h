/* ECDSA on the curve P-256, what a passkey signs with (ES256). The secret never picks a
 * branch or an address: every point is added the same way (Renes, Costello, Batina 2015,
 * complete formulas), and the number each signature needs comes from the key and the
 * message (RFC 6979), so a weak random source cannot give the key away. */
#ifndef PLAYER_P256_H
#define PLAYER_P256_H

#include <stddef.h>
#include <stdint.h>

/* 32 random bytes to a key. -1 (once in 4 billion): try other bytes. */
int p256_public(const uint8_t key[32], uint8_t x[32], uint8_t y[32]);
void p256_sign(const uint8_t key[32], const uint8_t hash[32], uint8_t r[32], uint8_t s[32]);
/* r and s as DER, for the wire. Returns its length, at most 72. */
size_t p256_der(const uint8_t r[32], const uint8_t s[32], uint8_t out[72]);
int p256_verify(const uint8_t x[32], const uint8_t y[32], const uint8_t hash[32], const uint8_t r[32], const uint8_t s[32]);

#endif
