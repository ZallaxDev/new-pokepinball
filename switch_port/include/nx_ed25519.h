/*
 * Ed25519 signatures checked (RFC 8032), for the game's updates: no library
 * that every platform's build has does it. It only checks: there is nothing
 * secret here, so nothing runs in constant time.
 */
#ifndef NX_ED25519_H
#define NX_ED25519_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool NxEd25519_Good(const uint8_t signature[64], const void *message, size_t size, const uint8_t key[32]);

#endif
