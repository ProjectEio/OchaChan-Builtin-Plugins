#include "core/io/file_access_memory.h"

extern "C" const uint8_t *brotato_pack_data(const char *, uint64_t *);

// Each FileAccessPack owns its cursor. The original read path stays available
// for other packs and when the kernel cannot map the main pack.
static FileAccess *open_brotato_pack(const String &path) {
    uint64_t size = 0;
    const uint8_t *data = brotato_pack_data(path.utf8().get_data(), &size);
    if (!data) return FileAccess::open(path, FileAccess::READ);
    FileAccessMemory *file = memnew(FileAccessMemory);
    file->open_custom(data, size);
    return file;
}
