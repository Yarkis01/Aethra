#include "platform/album.h"

#include <stdlib.h>

// The simulator has no album: the drive shows empty

bool platform_album_open(void) {
    return false;
}

void platform_album_close(void) {
}

int platform_album_list(PlatformAlbumFile **files) {
    *files = NULL;
    return 0;
}

bool platform_album_read(const PlatformAlbumFile *file, uint64_t offset, void *buffer, size_t size) {
    (void)file;
    (void)offset;
    (void)buffer;
    (void)size;
    return false;
}
