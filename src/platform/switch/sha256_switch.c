#include "shared/sha256.h"

#include <switch.h>

// The hashes run on the cryptographic instructions of the processor, through libnx: many times faster than in C

_Static_assert(sizeof(Sha256Context) <= sizeof(Sha256Hasher), "Sha256Hasher is too small for the hash of libnx");
_Static_assert(SHA256_SIZE == SHA256_HASH_SIZE, "SHA-256 hashes are 32 bytes");

void sha256_init(Sha256Hasher *context) {
    sha256ContextCreate((Sha256Context *)context);
}

void sha256_update(Sha256Hasher *context, const void *data, size_t size) {
    sha256ContextUpdate((Sha256Context *)context, data, size);
}

void sha256_final(Sha256Hasher *context, uint8_t *hash) {
    sha256ContextGetHash((Sha256Context *)context, hash);
}

void sha256_calculate(const void *data, size_t size, uint8_t *hash) {
    sha256CalculateHash(hash, data, size);
}
