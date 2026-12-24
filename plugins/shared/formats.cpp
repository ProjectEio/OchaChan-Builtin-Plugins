#include "formats.hpp"
#include "runtime/io.hpp"

using namespace ocha::runtime;

// Zero-STL archive header inspector so -nostdlib++ ARM64 modules stay tiny.
static bool inspectPackedCount(InspectHeader inspect, const char *absPath, const char **outFmt, u32 *outCount) {
    FILE *f = openBinary(absPath, "rb");
    if (!f)
        return false;
    u64 size = seekOffset(f, 0, SEEK_END) ? tellOffset(f) : 0;
    u8 h[16]{};
    bool ok = size >= 8 && seekOffset(f, 0, SEEK_SET) &&
              fread(h, 1, size < 16 ? size_t(size) : 16, f) >= 8;
    fclose(f);
    if (!ok)
        return false;
    return inspect(h, size, outFmt, outCount);
}

int ocha_index_game(ocha_session h, InspectHeader inspect) {
    const char *entry = ocha_get(h, OCHA_FIELD_ENTRY);
    char full[2048];
    const char *fmt = nullptr;
    u32 count = 0;
    if (inspect && entry && *entry && joinPath(full, sizeof(full), ocha_data_dir(h), entry) &&
        inspectPackedCount(inspect, full, &fmt, &count)) {
        char msg[192];
        snprintf(msg, sizeof(msg), "%s 归档包含 %u 个资源。此插件仅支持索引，无法运行剧本。", fmt, count);
        return ocha_index_only(h, msg);
    }
    return ocha_index_only(h, "已识别资源格式。此插件仅支持索引。");
}
