#ifndef AETHRA_SHARED_SHA256_H
#define AETHRA_SHARED_SHA256_H

#include <stddef.h>
#include <stdint.h>

/** Size of a SHA-256 hash, in bytes. */
#define SHA256_SIZE 32

/** Size of the blocks SHA-256 works on, in bytes. */
#define SHA256_BLOCK_BYTES 64

/** Room for the state of a hash, whichever implementation the platform uses. */
#define SHA256_HASHER_WORDS 16

/**
 * @brief State of a SHA-256 hash being computed in several parts. Its content belongs to the implementation:
 * the code in C on desktop, the instructions of the processor on the Switch.
 */
typedef struct {
    uint64_t storage[SHA256_HASHER_WORDS];
} Sha256Hasher;

/**
 * @brief Starts a new hash.
 * @param context Context to initialize.
 */
void sha256_init(Sha256Hasher *context);

/**
 * @brief Adds data to a hash.
 * @param context Context started with sha256_init().
 * @param data Data to add.
 * @param size Size of the data, in bytes.
 */
void sha256_update(Sha256Hasher *context, const void *data, size_t size);

/**
 * @brief Ends a hash and writes it.
 * @param context Context of the hash, which must be started again before being reused.
 * @param hash Buffer of SHA256_SIZE bytes receiving the hash.
 */
void sha256_final(Sha256Hasher *context, uint8_t *hash);

/**
 * @brief Computes the hash of data in one call.
 * @param data Data to hash.
 * @param size Size of the data, in bytes.
 * @param hash Buffer of SHA256_SIZE bytes receiving the hash.
 */
void sha256_calculate(const void *data, size_t size, uint8_t *hash);

#endif
