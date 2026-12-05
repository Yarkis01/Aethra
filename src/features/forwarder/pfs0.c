#include "features/forwarder/pfs0.h"

#include <string.h>

#define PFS0_MAGIC "PFS0"
#define PFS0_HEADER_SIZE 0x10
#define PFS0_ENTRY_SIZE 0x18

/** The string table is padded so that the file data starts on this alignment. */
#define PFS0_DATA_ALIGNMENT 0x20

bool pfs0_build(const ArchiveFile *files, int count, ByteBuffer *out) {
    size_t names_size = 0;
    for (int index = 0; index < count; index++) names_size += strlen(files[index].name) + 1;

    size_t tables_size = PFS0_HEADER_SIZE + (size_t)count * PFS0_ENTRY_SIZE;
    size_t string_table_size = byte_align(tables_size + names_size, PFS0_DATA_ALIGNMENT) - tables_size;

    byte_buffer_append(out, PFS0_MAGIC, 4);
    byte_buffer_append_u32(out, (uint32_t)count);
    byte_buffer_append_u32(out, (uint32_t)string_table_size);
    byte_buffer_append_u32(out, 0);

    // Offsets of the data are relative to the end of the string table
    uint64_t data_offset = 0;
    uint32_t name_offset = 0;
    for (int index = 0; index < count; index++) {
        byte_buffer_append_u64(out, data_offset);
        byte_buffer_append_u64(out, files[index].size);
        byte_buffer_append_u32(out, name_offset);
        byte_buffer_append_u32(out, 0);
        data_offset += files[index].size;
        name_offset += (uint32_t)strlen(files[index].name) + 1;
    }

    for (int index = 0; index < count; index++) byte_buffer_append(out, files[index].name, strlen(files[index].name) + 1);
    byte_buffer_append_zeros(out, string_table_size - names_size);

    for (int index = 0; index < count; index++) byte_buffer_append(out, files[index].data, files[index].size);
    return !out->is_failed;
}
