#ifndef AETHRA_SHARED_AES128_CTR_H
#define AETHRA_SHARED_AES128_CTR_H

#include <stddef.h>
#include <stdint.h>

/** Size of an AES-128 key, in bytes. */
#define AES128_KEY_SIZE 16

/** Size of an AES block, and of the counter of the CTR mode, in bytes. */
#define AES_BLOCK_SIZE 16

/** Room for the state of a cipher, whichever implementation the platform uses. */
#define AES128_CTR_WORDS 40

/**
 * @brief AES-128 in CTR mode, which encrypts and decrypts alike. Its content belongs to the implementation: the code
 * in C on desktop, the instructions of the processor on the Switch.
 */
typedef struct {
    uint64_t storage[AES128_CTR_WORDS];
} Aes128Ctr;

/**
 * @brief Starts a cipher.
 * @param cipher Cipher to start.
 * @param key Key of AES128_KEY_SIZE bytes.
 * @param counter Counter of the first block, AES_BLOCK_SIZE bytes, big endian.
 */
void aes128_ctr_init(Aes128Ctr *cipher, const uint8_t *key, const uint8_t *counter);

/**
 * @brief Encrypts or decrypts the next bytes of the stream, in place. Calls may split the stream anywhere.
 * @param cipher Cipher started with aes128_ctr_init().
 * @param data Bytes, replaced by their result.
 * @param size Number of bytes.
 */
void aes128_ctr_crypt(Aes128Ctr *cipher, uint8_t *data, size_t size);

#endif
