#include "shared/aes128_ctr.h"

#include <switch.h>

// The cipher runs on the cryptographic instructions of the processor, through libnx: many times faster than in C

_Static_assert(sizeof(Aes128CtrContext) <= sizeof(Aes128Ctr), "Aes128Ctr is too small for the cipher of libnx");
_Static_assert(AES128_KEY_SIZE == 16 && AES_BLOCK_SIZE == 16, "AES-128 works on 16 byte keys and blocks");

void aes128_ctr_init(Aes128Ctr *cipher, const uint8_t *key, const uint8_t *counter) {
    aes128CtrContextCreate((Aes128CtrContext *)cipher, key, counter);
}

void aes128_ctr_crypt(Aes128Ctr *cipher, uint8_t *data, size_t size) {
    aes128CtrCrypt((Aes128CtrContext *)cipher, data, data, size);
}
