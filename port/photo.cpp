/* The photos of the game (Photo Studio, Live Studio) and the photos\ folder
 * beside the port, in place of the console's photo column:
 *   - a photo taken in the game is saved there (JPG or PNG, the game's choice);
 *   - a picture put there can be chosen as the Photo Studio's background.
 * The runtime has none of these functions (cellJpgEnc, cellPngEnc, cellPhoto*):
 * the title was told "OK", then waited forever for the answer.
 * The structures are the ones this title fills and reads. */
#include "os.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <vector>
#include "ppu_context.h"
#include "../../libs/codec/stb_image.h"         /* from runtime/ppu, on the include path */
#include "../../libs/codec/stb_image_write.h"
#include "photo_fit.h"

namespace fs = std::filesystem;
typedef std::vector<unsigned char> Bytes;

extern "C" {
extern uint8_t* vm_base;
extern uint32_t ppu_hle_inject_base;
extern void (*g_ps3_fs_redirect)(const char* guest, char* host, size_t cap);
int  cellfs_translate_path(const char* ps3_path, char* host_buf, size_t buf_size);
int  cellSysutilQueueGuestCallbackArgs(uint32_t opd, const uint64_t args[8]);
void ps3_hle_register_ctx(uint32_t nid, const char* name, void (*fn)(ppu_context*));
}
int diva_menu_pick(const wchar_t* title, const std::vector<std::wstring>& rows, int focus);   /* options_menu.cpp */
const wchar_t* diva_tr(const wchar_t* en);

static fs::path s_photos;

static uint32_t rd32(uint32_t a) { const uint8_t* p = vm_base + a; return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void wr32(uint32_t a, uint32_t v) { for (int i = 0; i < 4; i++) vm_base[a + i] = (uint8_t)(v >> (24 - 8 * i)); }
static void wr16(uint32_t a, uint32_t v) { vm_base[a] = (uint8_t)(v >> 8); vm_base[a + 1] = (uint8_t)v; }
static uint32_t arg(ppu_context* c, int i) { return (uint32_t)c->gpr[3 + i]; }
static void ret(ppu_context* c, uint32_t v) { c->gpr[3] = (uint64_t)(int64_t)(int32_t)v; }

static fs::path host(const std::string& guest)
{
    char p[1100] = "";
    if (g_ps3_fs_redirect) g_ps3_fs_redirect(guest.c_str(), p, sizeof p);
    if (!p[0] && cellfs_translate_path(guest.c_str(), p, sizeof p) != 0) return {};
    return p;
}
static std::string guest_file(uint32_t dir, uint32_t file)
{
    std::string s = (const char*)vm_base + dir;
    if (s.empty() || s.back() != '/') s += '/';
    return s + ((const char*)vm_base + file);
}
static bool write_file(const fs::path& p, const Bytes& b)
{
    FILE* f = os_fopen(p, "wb");
    if (!f) return false;
    const bool ok = fwrite(b.data(), 1, b.size(), f) == b.size();
    return fclose(f) == 0 && ok;
}
static bool read_file(const fs::path& p, Bytes& b)
{
    std::error_code ec;
    const auto n = fs::file_size(p, ec);
    FILE* f = ec || n > 64u << 20 ? nullptr : os_fopen(p, "rb");
    if (!f) return false;
    b.resize((size_t)n);
    const bool ok = fread(b.data(), 1, b.size(), f) == b.size();
    fclose(f);
    return ok;
}

/* The console answers later, never during the call: the title notes that it waits
 * after the call returns, and would drop an earlier answer. */
static void answer(uint32_t func, uint64_t a, uint64_t b, uint64_t c = 0)
{
    std::thread([=] {
        Sleep(100);
        const uint64_t args[8] = { a, b, c };
        cellSysutilQueueGuestCallbackArgs(func, args);
    }).detach();
}

/* ---- cellJpgEnc / cellPngEnc: one picture at a time, encoded in the call ---- */
enum { ERR_ARG = 0x91, ERR_EMPTY = 0x94, ERR_FATAL = 0x96, ERR_OVERFLOW = 0xA3, ERR_FILE_OPEN = 0xA4 };
struct Encoder { uint32_t error_base; uint32_t info[6]; bool done; };
static Encoder s_jpg = { 0x80611100u, {}, false }, s_png = { 0x80611200u, {}, false };

static void enc_attr(ppu_context* c)          /* (config, attr*) */
{
    const uint32_t a = arg(c, 1);
    memset(vm_base + a, 0, 16);
    wr32(a, 0x10000);                         /* work memory: we need none, the title wants some */
    vm_base[a + 4] = 1;                       /* command queue depth */
    ret(c, 0);
}
template <Encoder& E> static void enc_open(ppu_context* c) { E.done = false; wr32(arg(c, 2), 1); ret(c, 0); }
static void enc_ok(ppu_context* c) { ret(c, 0); }

static void put(void* ctx, void* data, int n)
{
    Bytes& b = *(Bytes*)ctx;
    b.insert(b.end(), (unsigned char*)data, (unsigned char*)data + n);
}

static uint32_t encode(Encoder& e, bool png, uint32_t pic, uint32_t par, uint32_t out)
{
    const uint32_t w = rd32(pic), h = rd32(pic + 4);
    const uint32_t pitch = png ? rd32(pic + 8) : w * 4;
    const uint32_t space = rd32(pic + (png ? 12 : 8)), src = rd32(pic + (png ? 24 : 12));
    if (!w || !h || w > 4096 || h > 4096 || pitch < w * 4 || !src || (space != 10 && space != 20))
        return e.error_base + ERR_ARG;        /* 10 RGBA, 20 ARGB: all this title uses */
    Bytes rgb((size_t)w * h * 3), file;       /* the alpha left by the renderer is no part of a photo */
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++)
            memcpy(&rgb[((size_t)y * w + x) * 3], vm_base + src + y * pitch + x * 4 + (space == 20), 3);
    const uint32_t quality = png ? 0 : rd32(par + 16);
    if (!(png ? stbi_write_png_to_func(put, &file, (int)w, (int)h, 3, rgb.data(), (int)w * 3)
              : stbi_write_jpg_to_func(put, &file, (int)w, (int)h, 3, rgb.data(), quality ? (int)quality : 85)))
        return e.error_base + ERR_FATAL;

    const uint32_t where = rd32(out), name = rd32(out + 4), mem = rd32(out + 8), limit = rd32(out + 12);
    if (where == 0) {
        const fs::path p = host((const char*)vm_base + name);
        std::error_code ec;
        fs::create_directories(p.parent_path(), ec);
        if (!write_file(p, file)) return e.error_base + ERR_FILE_OPEN;
    } else {
        if (!mem || file.size() > limit) return e.error_base + ERR_OVERFLOW;
        memcpy(vm_base + mem, file.data(), file.size());
    }
    const uint32_t info[6] = { 0, where, name, mem, limit, (uint32_t)file.size() };
    memcpy(e.info, info, sizeof info);
    e.done = true;
    printf("[photo] %s %ux%u, %u bytes\n", png ? "PNG" : "JPG", w, h, info[5]);
    return 0;
}
static void jpg_encode(ppu_context* c) { ret(c, encode(s_jpg, false, arg(c, 1), arg(c, 2), arg(c, 3))); }
static void png_encode(ppu_context* c) { ret(c, encode(s_png, true, arg(c, 1), arg(c, 2), arg(c, 3))); }

template <Encoder& E> static void enc_wait_output(ppu_context* c)     /* (handle, streams*, block) */
{
    if (arg(c, 1)) wr32(arg(c, 1), E.done);
    ret(c, E.done ? 0 : E.error_base + ERR_EMPTY);
}
template <Encoder& E> static void enc_stream_info(ppu_context* c)     /* (handle, info*) */
{
    if (!E.done) { ret(c, E.error_base + ERR_EMPTY); return; }
    for (int i = 0; i < 6; i++) wr32(arg(c, 1) + 4 * i, E.info[i]);
    E.done = false;
    ret(c, 0);
}

/* ---- cellPhotoUtility: the photo goes to the photos folder ---- */
static void export_init(ppu_context* c) { answer(arg(c, 1), 0, arg(c, 2)); ret(c, 0); }   /* (version, func, user) */
static void export_end(ppu_context* c)  { answer(arg(c, 0), 0, arg(c, 1)); ret(c, 0); }   /* (func, user) */
static void export_file(ppu_context* c)       /* (dir, file, param*, func, user) */
{
    const fs::path src = host(guest_file(arg(c, 0), arg(c, 1)));
    SYSTEMTIME t; GetLocalTime(&t);
    wchar_t base[64];
    swprintf(base, 64, L"Photo_%04d-%02d-%02d_%02d-%02d-%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::error_code ec;
    fs::create_directories(s_photos, ec);
    fs::path dst = s_photos / (base + src.extension().wstring());
    for (int k = 2; fs::exists(dst, ec) && k < 100; k++)
        dst = s_photos / (base + (L"_" + std::to_wstring(k)) + src.extension().wstring());
    const bool ok = fs::copy_file(src, dst, ec);
    if (ok) { std::error_code e2; fs::remove(src, e2); }      /* a move, as on the console */
    printf("[photo] export %s: %s\n", dst.filename().string().c_str(), ok ? "saved" : ec.message().c_str());
    answer(arg(c, 3), ok ? 0 : 0x8002C204u, arg(c, 4));       /* ACCESS_ERROR: "could not save" */
    ret(c, 0);
}

/* ---- cellPhotoImportUtil: a picture of the photos folder as a background ---- */
static bool is_picture(const fs::path& p)
{
    const std::wstring e = p.extension().wstring();
    return !_wcsicmp(e.c_str(), L".jpg") || !_wcsicmp(e.c_str(), L".jpeg") || !_wcsicmp(e.c_str(), L".png");
}
static void import_run(std::string dir, uint32_t max_size, uint32_t func, uint32_t user)
{
    const uint32_t data = ppu_hle_inject_base + 0x60100u, sub = data + 0x660;    /* after cellSearch's result */
    memset(vm_base + data, 0, 0x680);
    wr32(data + 0x640, sub);
    std::error_code ec;
    std::vector<fs::path> files;
    for (fs::directory_iterator it(s_photos, ec), end; !ec && it != end; it.increment(ec))
        if (is_picture(it->path())) files.push_back(it->path());
    std::sort(files.begin(), files.end());
    std::vector<std::wstring> rows;
    for (auto& f : files) rows.push_back(f.filename().wstring());
    if (files.empty()) rows.push_back(diva_tr(L"No picture: put JPG or PNG files in the \"photos\" folder"));
    const int r = diva_menu_pick(diva_tr(L"CHOOSE A PICTURE"), rows, 0);
    uint32_t result = 1;                      /* CELL_CANCEL */
    if (r >= 0 && r < (int)files.size()) {
        Bytes b;
        int w = 0, h = 0, n = 0;
        result = 0x8002C705u;                 /* COPY */
        if (read_file(files[r], b) && stbi_info_from_memory(b.data(), (int)b.size(), &w, &h, &n)) {
            const int turn = photo_turn(b);
            if ((turn > 1 || w > 1920 || h > 1080 || b.size() > max_size) && (int64_t)w * h <= 200000000) {
                if (unsigned char* px = stbi_load_from_memory(b.data(), (int)b.size(), &w, &h, &n, 3)) {
                    const Bytes rgb = photo_fit(px, w, h, turn, 1920, 1080);
                    stbi_image_free(px);
                    b.clear();
                    stbi_write_jpg_to_func(put, &b, w, h, 3, rgb.data(), 90);
                }
            }
        }
        if (!b.empty() && b.size() <= max_size && w) {
            const bool png = b[0] == 0x89;
            const char* name = png ? "import.png" : "import.jpg";
            const fs::path to = host(dir + "/" + name);
            fs::create_directories(to.parent_path(), ec);
            if (write_file(to, b)) {
                strcpy((char*)vm_base + data, name);
                wr32(sub, (uint32_t)w); wr32(sub + 4, (uint32_t)h); wr32(sub + 8, png ? 2 : 1);
                result = 0;
            }
        }
        printf("[photo] import %dx%d -> 0x%X\n", w, h, result);
    }
    answer(func, (uint64_t)(int64_t)(int32_t)result, data, user);
}
static void import2(ppu_context* c)           /* (version, dir, param*, func, user) */
{
    std::thread(import_run, std::string((const char*)vm_base + arg(c, 1)), rd32(arg(c, 2)), arg(c, 3), arg(c, 4)).detach();
    ret(c, 0);
}

/* ---- cellPhotoDecodeUtil ---- */
static void decode_init(ppu_context* c) { answer(arg(c, 2), 0, arg(c, 3)); ret(c, 0); }   /* (version, container, func, user) */
static void decode_file(ppu_context* c)       /* (dir, file, set*, return*): RGBA of the size asked */
{
    const uint32_t set = arg(c, 2), back = arg(c, 3), dst = rd32(set);
    const int mw = vm_base[set + 4] << 8 | vm_base[set + 5], mh = vm_base[set + 6] << 8 | vm_base[set + 7];
    Bytes b;
    int w = 0, h = 0, n = 0;
    unsigned char* px = read_file(host(guest_file(arg(c, 0), arg(c, 1))), b)
                      ? stbi_load_from_memory(b.data(), (int)b.size(), &w, &h, &n, 4) : nullptr;
    const bool ok = px && dst && w <= mw && h <= mh;
    if (ok) {
        for (int y = 0; y < h; y++) memcpy(vm_base + dst + (size_t)y * mw * 4, px + (size_t)y * w * 4, (size_t)w * 4);
        memset(vm_base + back, 0, 12);
        wr16(back, (uint32_t)w); wr16(back + 2, (uint32_t)h);
    }
    stbi_image_free(px);
    printf("[photo] decode %dx%d (room %dx%d): %s\n", w, h, mw, mh, ok ? "ok" : "failed");
    ret(c, ok ? 0 : 0x8002C904u);
}

extern "C" void diva_photo_init(const char* root)
{
    s_photos = fs::path(root) / "photos";
    std::error_code ec;
    fs::create_directories(s_photos, ec);
}

extern "C" void diva_photo_register(void)
{
    ps3_hle_register_ctx(0x12D9B6C5u, "cellJpgEncQueryAttr",      enc_attr);
    ps3_hle_register_ctx(0xA4BFAE51u, "cellJpgEncOpen",           enc_open<s_jpg>);
    ps3_hle_register_ctx(0x969FC5F7u, "cellJpgEncClose",          enc_ok);
    ps3_hle_register_ctx(0x2AE79BE8u, "cellJpgEncWaitForInput",   enc_ok);
    ps3_hle_register_ctx(0xA9E81214u, "cellJpgEncEncodePicture",  jpg_encode);
    ps3_hle_register_ctx(0x9B4E3A74u, "cellJpgEncWaitForOutput",  enc_wait_output<s_jpg>);
    ps3_hle_register_ctx(0x4262E880u, "cellJpgEncGetStreamInfo",  enc_stream_info<s_jpg>);
    ps3_hle_register_ctx(0x496CFCD0u, "cellPngEncQueryAttr",      enc_attr);
    ps3_hle_register_ctx(0x19256DC5u, "cellPngEncOpen",           enc_open<s_png>);
    ps3_hle_register_ctx(0x117CD726u, "cellPngEncClose",          enc_ok);
    ps3_hle_register_ctx(0x662BD637u, "cellPngEncWaitForInput",   enc_ok);
    ps3_hle_register_ctx(0x5B546CA4u, "cellPngEncEncodePicture",  png_encode);
    ps3_hle_register_ctx(0x90EF2963u, "cellPngEncWaitForOutput",  enc_wait_output<s_png>);
    ps3_hle_register_ctx(0x585269BCu, "cellPngEncGetStreamInfo",  enc_stream_info<s_png>);
    ps3_hle_register_ctx(0x08CBD8E1u, "cellPhotoExportInitialize2", export_init);
    ps3_hle_register_ctx(0x09CE84ACu, "cellPhotoExportFromFile",  export_file);
    ps3_hle_register_ctx(0xED4A0148u, "cellPhotoExportFinalize",  export_end);
    ps3_hle_register_ctx(0x1AB8DF55u, "cellPhotoImport2",         import2);
    ps3_hle_register_ctx(0x0F424ECBu, "cellPhotoDecodeInitialize2", decode_init);
    ps3_hle_register_ctx(0x28B22E44u, "cellPhotoDecodeFromFile",  decode_file);
    ps3_hle_register_ctx(0xAD7D8F38u, "cellPhotoDecodeFinalize",  export_end);
}
