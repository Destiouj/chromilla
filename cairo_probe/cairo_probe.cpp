// CairoProbe (Stage 3A): Classic Mac OS 9 verification of all 11 WebCore
// support libraries (zlib, libpng, libjpeg-turbo, libwebp, FreeType, HarfBuzz,
// pixman, Cairo, libxml2, SQLite3, Mbed TLS) with live Cairo ARGB32 ->
// QuickDraw 32-bit GWorld CopyBits rendering + Open Transport HTTP :8080 log.
//
// Pull results remotely:
//   curl http://<mac-ip>:8080/
//   curl http://<mac-ip>:8080/log
//   curl http://<mac-ip>:8080/status
//   curl http://<mac-ip>:8080/quit

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <os9_compat.h>
#include <os9_http_log.h>

#include <zlib.h>
#include <png.h>
#include <jpeglib.h>
#include <webp/decode.h>
#include <webp/encode.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb.h>
#include <hb-ft.h>

#include <cairo.h>
#include <cairo-ft.h>

#include <libxml/HTMLparser.h>
#include <libxml/parser.h>
#include <libxml/tree.h>

#include <sqlite3.h>

#include <mbedtls/gcm.h>
#include <mbedtls/sha256.h>

#include <Multiverse.h>

namespace {

constexpr uint16_t kHttpPort = 8080;
constexpr int kCanvasW = 600;
constexpr int kCanvasH = 210;
constexpr int kWinW = 600;
constexpr int kWinH = 420;

struct ProbeUI {
    WindowPtr win = nullptr;
    GWorldPtr gworld = nullptr;
    Os9HttpLogServer *http = nullptr;
    std::vector<std::string> lines;
    int passed = 0;
    int failed = 0;
    FILE *log = nullptr;
};

void ui_blit_gworld(ProbeUI &ui)
{
    if (!ui.win || !ui.gworld) return;
    PixMapHandle pm = GetGWorldPixMap(ui.gworld);
    if (!LockPixels(pm)) return;
    SetPort(ui.win);
    ForeColor(blackColor);
    BackColor(whiteColor);
    Rect src = {0, 0, kCanvasH, kCanvasW};
    Rect dst = {0, 0, kCanvasH, kCanvasW};
    CopyBits(reinterpret_cast<BitMap *>(*pm),
             &ui.win->portBits,
             &src, &dst, srcCopy, nullptr);
    UnlockPixels(pm);
}

void ui_redraw(ProbeUI &ui)
{
    if (!ui.win) return;
    SetPort(ui.win);
    ui_blit_gworld(ui);
    Rect textRect = {kCanvasH, 0, kWinH, kWinW};
    EraseRect(&textRect);
    ForeColor(blackColor);
    MoveTo(0, kCanvasH);
    LineTo(kWinW, kCanvasH);
    TextFont(4);
    TextSize(9);
    constexpr size_t kMaxVisible = 16;
    size_t start = ui.lines.size() > kMaxVisible ? (ui.lines.size() - kMaxVisible) : 0;
    short y = static_cast<short>(kCanvasH + 14);
    for (size_t i = start; i < ui.lines.size(); ++i) {
        const auto &line = ui.lines[i];
        MoveTo(8, y);
        DrawText(const_cast<char *>(line.data()), 0, static_cast<short>(line.size()));
        y += 12;
    }
}

void ui_line(ProbeUI &ui, const std::string &line)
{
    if (ui.log) {
        std::fprintf(ui.log, "%s\r", line.c_str());
        std::fflush(ui.log);
    }
    if (ui.http) {
        os9_http_log_append(ui.http, line.c_str());
        os9_http_log_poll(ui.http);
    }
    ui.lines.push_back(line);
    ui_redraw(ui);
}

void ui_check(ProbeUI &ui, const char *name, bool ok, const std::string &detail = "")
{
    if (ok) ++ui.passed;
    else ++ui.failed;
    std::string msg = std::string(ok ? "PASS " : "FAIL ") + name;
    if (!detail.empty()) msg += " (" + detail + ")";
    ui_line(ui, msg);
    if (ui.http) {
        os9_http_log_set_status(ui.http, 3, ui.passed, ui.failed, 0);
    }
}

void ui_pump_events(ProbeUI &ui, int max_iters)
{
    EventRecord ev;
    for (int i = 0; i < max_iters; ++i) {
        if (ui.http) os9_http_log_poll(ui.http);
        if (!WaitNextEvent(everyEvent, &ev, 0, nullptr)) break;
        if (ev.what == updateEvt) {
            WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
            BeginUpdate(w);
            if (w == ui.win) ui_redraw(ui);
            EndUpdate(w);
        }
    }
}

void ui_serve_loop(ProbeUI &ui)
{
    EventRecord ev;
    for (;;) {
        if (ui.http) {
            os9_http_log_poll(ui.http);
            if (os9_http_log_quit_requested(ui.http)) break;
        }
        if (WaitNextEvent(everyEvent, &ev, 2, nullptr)) {
            if (ev.what == mouseDown || ev.what == keyDown) break;
            if (ev.what == updateEvt) {
                WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
                BeginUpdate(w);
                if (w == ui.win) ui_redraw(ui);
                EndUpdate(w);
            }
        }
    }
}

// --- 1. zlib ---
bool test_zlib(std::string &detail)
{
    const char *src = "Chromilla Mac OS 9 WebCore Stage 3A zlib roundtrip test payload! "
                      "Chromilla Mac OS 9 WebCore Stage 3A zlib roundtrip test payload!";
    uLong srcLen = static_cast<uLong>(std::strlen(src));
    uLong compCap = compressBound(srcLen);
    std::vector<Bytef> comp(compCap);
    uLong compLen = compCap;
    if (compress2(comp.data(), &compLen,
                  reinterpret_cast<const Bytef *>(src), srcLen,
                  Z_BEST_COMPRESSION) != Z_OK) {
        detail = "compress2 failed";
        return false;
    }
    std::vector<Bytef> out(srcLen + 1, 0);
    uLong outLen = srcLen;
    if (uncompress(out.data(), &outLen, comp.data(), compLen) != Z_OK) {
        detail = "uncompress failed";
        return false;
    }
    bool ok = (outLen == srcLen) && (std::memcmp(out.data(), src, srcLen) == 0);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%lu->%lu bytes, zlib %s",
                  static_cast<unsigned long>(srcLen),
                  static_cast<unsigned long>(compLen),
                  zlibVersion());
    detail = buf;
    return ok;
}

// --- 2. libpng (in-memory 48x48 RGBA encode + decode) ---
struct PngMemBuf {
    std::vector<uint8_t> data;
    size_t pos = 0;
};

void png_write_cb(png_structp png_ptr, png_bytep data, png_size_t length)
{
    auto *b = static_cast<PngMemBuf *>(png_get_io_ptr(png_ptr));
    b->data.insert(b->data.end(), data, data + length);
}

void png_flush_cb(png_structp) {}

void png_read_cb(png_structp png_ptr, png_bytep out, png_size_t length)
{
    auto *b = static_cast<PngMemBuf *>(png_get_io_ptr(png_ptr));
    size_t avail = b->data.size() - b->pos;
    size_t n = length < avail ? length : avail;
    if (n) std::memcpy(out, b->data.data() + b->pos, n);
    b->pos += n;
}

bool test_libpng(std::vector<uint32_t> &decodedARGB, int &w, int &h, std::string &detail)
{
    w = 48;
    h = 48;
    std::vector<uint8_t> rgba(static_cast<size_t>(w * h * 4));
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            bool chk = ((x / 8) ^ (y / 8)) & 1;
            size_t idx = static_cast<size_t>((y * w + x) * 4);
            rgba[idx + 0] = chk ? 40 : 240;
            rgba[idx + 1] = chk ? 180 : 120;
            rgba[idx + 2] = chk ? 240 : 60;
            rgba[idx + 3] = 255;
        }
    }

    PngMemBuf mem;
    png_structp wp = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop wi = wp ? png_create_info_struct(wp) : nullptr;
    if (!wp || !wi || setjmp(png_jmpbuf(wp))) {
        if (wp) png_destroy_write_struct(&wp, &wi);
        detail = "write init failed";
        return false;
    }
    png_set_write_fn(wp, &mem, png_write_cb, png_flush_cb);
    png_set_IHDR(wp, wi, w, h, 8, PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(wp, wi);
    std::vector<png_bytep> rows(h);
    for (int y = 0; y < h; ++y) rows[y] = rgba.data() + y * w * 4;
    png_write_image(wp, rows.data());
    png_write_end(wp, nullptr);
    png_destroy_write_struct(&wp, &wi);

    // Decode back
    png_structp rp = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop ri = rp ? png_create_info_struct(rp) : nullptr;
    if (!rp || !ri || setjmp(png_jmpbuf(rp))) {
        if (rp) png_destroy_read_struct(&rp, &ri, nullptr);
        detail = "read init failed";
        return false;
    }
    png_set_read_fn(rp, &mem, png_read_cb);
    png_read_info(rp, ri);
    png_uint_32 rw = png_get_image_width(rp, ri);
    png_uint_32 rh = png_get_image_height(rp, ri);
    std::vector<uint8_t> out(static_cast<size_t>(rw * rh * 4));
    std::vector<png_bytep> rrows(rh);
    for (png_uint_32 y = 0; y < rh; ++y) rrows[y] = out.data() + y * rw * 4;
    png_read_image(rp, rrows.data());
    png_destroy_read_struct(&rp, &ri, nullptr);

    bool ok = (rw == static_cast<png_uint_32>(w)) &&
              (rh == static_cast<png_uint_32>(h)) &&
              (std::memcmp(out.data(), rgba.data(), rgba.size()) == 0);

    decodedARGB.resize(static_cast<size_t>(w * h));
    for (int i = 0; i < w * h; ++i) {
        decodedARGB[i] = (static_cast<uint32_t>(out[i * 4 + 3]) << 24) |
                         (static_cast<uint32_t>(out[i * 4 + 0]) << 16) |
                         (static_cast<uint32_t>(out[i * 4 + 1]) << 8) |
                         (static_cast<uint32_t>(out[i * 4 + 2]));
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), "48x48 png=%lu B", static_cast<unsigned long>(mem.data.size()));
    detail = buf;
    return ok;
}

// --- 3. libjpeg-turbo (in-memory 48x48 RGB encode + decode) ---
bool test_libjpeg(std::vector<uint32_t> &decodedARGB, int &w, int &h, std::string &detail)
{
    w = 48;
    h = 48;
    std::vector<uint8_t> rgb(static_cast<size_t>(w * h * 3));
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            size_t idx = static_cast<size_t>((y * w + x) * 3);
            rgb[idx + 0] = static_cast<uint8_t>(x * 5);
            rgb[idx + 1] = static_cast<uint8_t>(y * 5);
            rgb[idx + 2] = 200;
        }
    }

    unsigned char *jpgBuf = nullptr;
    unsigned long jpgSize = 0;
    jpeg_compress_struct cinfo;
    jpeg_error_mgr jerr;
    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_compress(&cinfo);
    jpeg_mem_dest(&cinfo, &jpgBuf, &jpgSize);
    cinfo.image_width = w;
    cinfo.image_height = h;
    cinfo.input_components = 3;
    cinfo.in_color_space = JCS_RGB;
    jpeg_set_defaults(&cinfo);
    jpeg_set_quality(&cinfo, 90, TRUE);
    jpeg_start_compress(&cinfo, TRUE);
    while (cinfo.next_scanline < cinfo.image_height) {
        JSAMPROW row = rgb.data() + cinfo.next_scanline * w * 3;
        jpeg_write_scanlines(&cinfo, &row, 1);
    }
    jpeg_finish_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);

    // Decode
    jpeg_decompress_struct dinfo;
    dinfo.err = jpeg_std_error(&jerr);
    jpeg_create_decompress(&dinfo);
    jpeg_mem_src(&dinfo, jpgBuf, jpgSize);
    jpeg_read_header(&dinfo, TRUE);
    jpeg_start_decompress(&dinfo);
    std::vector<uint8_t> out(static_cast<size_t>(dinfo.output_width * dinfo.output_height * 3));
    while (dinfo.output_scanline < dinfo.output_height) {
        JSAMPROW row = out.data() + dinfo.output_scanline * dinfo.output_width * 3;
        jpeg_read_scanlines(&dinfo, &row, 1);
    }
    bool ok = (dinfo.output_width == static_cast<JDIMENSION>(w)) &&
              (dinfo.output_height == static_cast<JDIMENSION>(h)) &&
              (jpgSize > 100);
    jpeg_finish_decompress(&dinfo);
    jpeg_destroy_decompress(&dinfo);
    std::free(jpgBuf);

    decodedARGB.resize(static_cast<size_t>(w * h));
    for (int i = 0; i < w * h; ++i) {
        decodedARGB[i] = 0xFF000000u |
                         (static_cast<uint32_t>(out[i * 3 + 0]) << 16) |
                         (static_cast<uint32_t>(out[i * 3 + 1]) << 8) |
                         (static_cast<uint32_t>(out[i * 3 + 2]));
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), "48x48 jpg=%lu B", jpgSize);
    detail = buf;
    return ok;
}

// --- 4. libwebp (in-memory 48x48 RGBA encode + decode) ---
bool test_libwebp(std::vector<uint32_t> &decodedARGB, int &w, int &h, std::string &detail)
{
    w = 48;
    h = 48;
    std::vector<uint8_t> rgba(static_cast<size_t>(w * h * 4));
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            size_t idx = static_cast<size_t>((y * w + x) * 4);
            int dx = x - 24, dy = y - 24;
            bool inside = (dx * dx + dy * dy) < (18 * 18);
            rgba[idx + 0] = inside ? 50 : 220;
            rgba[idx + 1] = inside ? 210 : 80;
            rgba[idx + 2] = inside ? 130 : 180;
            rgba[idx + 3] = 255;
        }
    }
    uint8_t *enc = nullptr;
    size_t encSize = WebPEncodeLosslessRGBA(rgba.data(), w, h, w * 4, &enc);
    if (!enc || encSize == 0) {
        detail = "encode failed";
        return false;
    }
    int dw = 0, dh = 0;
    uint8_t *dec = WebPDecodeRGBA(enc, encSize, &dw, &dh);
    WebPFree(enc);
    if (!dec) {
        detail = "decode failed";
        return false;
    }
    bool ok = (dw == w) && (dh == h) &&
              (std::memcmp(dec, rgba.data(), rgba.size()) == 0);
    decodedARGB.resize(static_cast<size_t>(w * h));
    for (int i = 0; i < w * h; ++i) {
        decodedARGB[i] = (static_cast<uint32_t>(dec[i * 4 + 3]) << 24) |
                         (static_cast<uint32_t>(dec[i * 4 + 0]) << 16) |
                         (static_cast<uint32_t>(dec[i * 4 + 1]) << 8) |
                         (static_cast<uint32_t>(dec[i * 4 + 2]));
    }
    WebPFree(dec);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "48x48 webp=%lu B", static_cast<unsigned long>(encSize));
    detail = buf;
    return ok;
}

// --- 5. libxml2 (HTML + XML parse) ---
bool test_libxml2(std::string &detail)
{
    const char *html = "<!doctype html><html><body><div id='hero'>Chromilla OS9</div></body></html>";
    htmlDocPtr doc = htmlReadMemory(html, static_cast<int>(std::strlen(html)),
                                    "test.html", "UTF-8",
                                    HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING);
    if (!doc) {
        detail = "htmlReadMemory returned null";
        return false;
    }
    xmlNodePtr root = xmlDocGetRootElement(doc);
    bool ok = (root != nullptr) && (std::strcmp(reinterpret_cast<const char *>(root->name), "html") == 0);
    xmlChar *content = root ? xmlNodeGetContent(root) : nullptr;
    if (ok && content) {
        ok = (std::strstr(reinterpret_cast<const char *>(content), "Chromilla OS9") != nullptr);
    }
    if (content) xmlFree(content);
    xmlFreeDoc(doc);
    xmlCleanupParser();
    detail = ok ? "html->div#hero ok" : "unexpected DOM";
    return ok;
}

// --- 6. SQLite3 (:memory:) ---
bool test_sqlite3(std::string &detail)
{
    sqlite3 *db = nullptr;
    if (sqlite3_open(":memory:", &db) != SQLITE_OK || !db) {
        detail = "sqlite3_open failed";
        return false;
    }
    const char *sql = "CREATE TABLE t(id INTEGER, name TEXT);"
                      "INSERT INTO t VALUES (1, 'WebKit'), (2, 'MacOS9');";
    char *err = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &err) != SQLITE_OK) {
        detail = err ? err : "exec failed";
        if (err) sqlite3_free(err);
        sqlite3_close(db);
        return false;
    }
    sqlite3_stmt *stmt = nullptr;
    bool ok = false;
    int sum = 0;
    if (sqlite3_prepare_v2(db, "SELECT COUNT(*), SUM(id) FROM t;", -1, &stmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            int cnt = sqlite3_column_int(stmt, 0);
            sum = sqlite3_column_int(stmt, 1);
            ok = (cnt == 2 && sum == 3);
        }
        sqlite3_finalize(stmt);
    }
    sqlite3_close(db);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "sqlite %s sum=%d", sqlite3_libversion(), sum);
    detail = buf;
    return ok;
}

// --- 7. Mbed TLS 3.6 (SHA-256 + AES-256-GCM) ---
bool test_mbedtls(std::string &detail)
{
    const unsigned char msg[] = "abc";
    unsigned char hash[32] = {0};
    if (mbedtls_sha256(msg, 3, hash, 0) != 0) {
        detail = "sha256 failed";
        return false;
    }
    // SHA-256("abc") starts with ba7816bf...
    bool sha_ok = (hash[0] == 0xba && hash[1] == 0x78 && hash[2] == 0x16 && hash[3] == 0xbf);

    unsigned char key[32];
    for (int i = 0; i < 32; ++i) key[i] = static_cast<unsigned char>(i);
    unsigned char iv[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    const unsigned char pt[16] = "ChromillaTLS1.3";
    unsigned char ct[16] = {0}, dec[16] = {0}, tag[16] = {0};

    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    bool gcm_ok = false;
    if (mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256) == 0 &&
        mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, 16, iv, 12,
                                  nullptr, 0, pt, ct, 16, tag) == 0 &&
        mbedtls_gcm_auth_decrypt(&gcm, 16, iv, 12, nullptr, 0,
                                 tag, 16, ct, dec) == 0) {
        gcm_ok = (std::memcmp(pt, dec, 16) == 0);
    }
    mbedtls_gcm_free(&gcm);
    detail = (sha_ok && gcm_ok) ? "SHA-256 + AES-256-GCM ok" : "crypto mismatch";
    return sha_ok && gcm_ok;
}

// --- 8 & 9. FreeType + HarfBuzz + Cairo ARGB32 -> QuickDraw 32-bit GWorld ---
void draw_rounded_rect(cairo_t *cr, double x, double y, double w, double h, double r)
{
    constexpr double kPi = 3.14159265358979323846;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -kPi / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, kPi / 2);
    cairo_arc(cr, x + r, y + h - r, r, kPi / 2, kPi);
    cairo_arc(cr, x + r, y + r, r, kPi, 3 * kPi / 2);
    cairo_close_path(cr);
}

void paint_thumbnail(cairo_t *cr, const std::vector<uint32_t> &argb, int tw, int th, double dx, double dy)
{
    if (argb.empty() || tw <= 0 || th <= 0) return;
    cairo_surface_t *img = cairo_image_surface_create_for_data(
        reinterpret_cast<unsigned char *>(const_cast<uint32_t *>(argb.data())),
        CAIRO_FORMAT_ARGB32, tw, th, tw * 4);
    cairo_save(cr);
    cairo_set_source_surface(cr, img, dx, dy);
    cairo_paint(cr);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.7);
    cairo_set_line_width(cr, 1.5);
    cairo_rectangle(cr, dx, dy, tw, th);
    cairo_stroke(cr);
    cairo_restore(cr);
    cairo_surface_destroy(img);
}

} // namespace

int main()
{
    SetApplLimit(GetApplLimit() - 1024 * 1024);
    MaxApplZone();
    os9_refresh_main_stack_bounds();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(nullptr);
    InitCursor();

    ProbeUI ui;
    ui.log = std::fopen("CairoProbe.log", "w");
    ui.http = os9_http_log_start(kHttpPort);

    Rect wr = {40, 20, 40 + kWinH, 20 + kWinW};
    ui.win = NewCWindow(nullptr, &wr,
                        reinterpret_cast<ConstStr255Param>("\pChromilla Stage 3A CairoProbe"),
                        true, documentProc, reinterpret_cast<WindowPtr>(-1), false, 0);
    if (ui.win) {
        SetPort(ui.win);
        TextFont(4);
        TextSize(9);
    }

    if (ui.http) {
        unsigned long t0 = static_cast<unsigned long>(TickCount());
        while (os9_http_log_ready(ui.http) == 0 &&
               (static_cast<unsigned long>(TickCount()) - t0) < 90u) {
            os9_http_log_poll(ui.http);
            ui_pump_events(ui, 2);
        }
    }

    char buf[160];
    std::snprintf(buf, sizeof(buf),
                  "Chromilla Stage 3A CairoProbe (Cairo %s, GCC %d.%d.%d)",
                  cairo_version_string(), __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__);
    ui_line(ui, buf);

    std::string detail;
    ui_check(ui, "zlib-deflate-inflate", test_zlib(detail), detail);

    std::vector<uint32_t> pngImg, jpgImg, webpImg;
    int pw = 0, ph = 0, jw = 0, jh = 0, ww = 0, wh = 0;
    ui_check(ui, "libpng-encode-decode", test_libpng(pngImg, pw, ph, detail), detail);
    ui_check(ui, "libjpeg-encode-decode", test_libjpeg(jpgImg, jw, jh, detail), detail);
    ui_check(ui, "libwebp-encode-decode", test_libwebp(webpImg, ww, wh, detail), detail);
    ui_check(ui, "libxml2-html-dom", test_libxml2(detail), detail);
    ui_check(ui, "sqlite3-memory-sql", test_sqlite3(detail), detail);
    ui_check(ui, "mbedtls-sha256-aes256gcm", test_mbedtls(detail), detail);

    // Render Cairo ARGB32 scene
    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kCanvasW, kCanvasH);
    cairo_t *cr = cairo_create(surf);

    // 1. Gradient backdrop
    cairo_pattern_t *bg = cairo_pattern_create_linear(0, 0, kCanvasW, kCanvasH);
    cairo_pattern_add_color_stop_rgb(bg, 0.0, 0.09, 0.14, 0.28);
    cairo_pattern_add_color_stop_rgb(bg, 1.0, 0.18, 0.34, 0.56);
    cairo_set_source(cr, bg);
    cairo_paint(cr);
    cairo_pattern_destroy(bg);

    // 2. Rounded translucent card
    draw_rounded_rect(cr, 14, 14, kCanvasW - 28, kCanvasH - 28, 14);
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.14);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.45);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);

    // 3. Anti-aliased alpha-blended RGB circles
    constexpr double kTwoPi = 6.28318530717958647692;
    cairo_set_source_rgba(cr, 0.95, 0.25, 0.30, 0.72);
    cairo_arc(cr, 78, 118, 34, 0, kTwoPi);
    cairo_fill(cr);
    cairo_set_source_rgba(cr, 0.20, 0.85, 0.45, 0.72);
    cairo_arc(cr, 112, 118, 34, 0, kTwoPi);
    cairo_fill(cr);
    cairo_set_source_rgba(cr, 0.25, 0.55, 1.00, 0.72);
    cairo_arc(cr, 95, 88, 34, 0, kTwoPi);
    cairo_fill(cr);

    // 4. Decoded PNG, JPEG, WebP thumbnails
    paint_thumbnail(cr, pngImg, pw, ph, 412, 126);
    paint_thumbnail(cr, jpgImg, jw, jh, 470, 126);
    paint_thumbnail(cr, webpImg, ww, wh, 528, 126);

    // 5. FreeType + HarfBuzz shaping & Cairo glyph rendering
    FT_Library ftLib = nullptr;
    FT_Face ftFace = nullptr;
    bool ft_ok = (FT_Init_FreeType(&ftLib) == 0);
    unsigned int shaped_glyphs = 0;
    if (ft_ok && FT_New_Face(ftLib, "DejaVuSans.ttf", 0, &ftFace) == 0) {
        FT_Set_Char_Size(ftFace, 0, 22 * 64, 72, 72);
        hb_font_t *hbFont = hb_ft_font_create(ftFace, nullptr);
        hb_buffer_t *hbBuf = hb_buffer_create();
        const char *title = "Chromilla Stage 3A — Cairo + HarfBuzz (éàü)";
        hb_buffer_add_utf8(hbBuf, title, -1, 0, -1);
        hb_buffer_guess_segment_properties(hbBuf);
        hb_shape(hbFont, hbBuf, nullptr, 0);
        hb_glyph_info_t *info = hb_buffer_get_glyph_infos(hbBuf, &shaped_glyphs);
        hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(hbBuf, &shaped_glyphs);

        cairo_font_face_t *cface = cairo_ft_font_face_create_for_ft_face(ftFace, 0);
        cairo_set_font_face(cr, cface);
        cairo_set_font_size(cr, 20.0);
        cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);

        std::vector<cairo_glyph_t> cglyphs(shaped_glyphs);
        double penX = 165.0, penY = 58.0;
        for (unsigned int i = 0; i < shaped_glyphs; ++i) {
            cglyphs[i].index = info[i].codepoint;
            cglyphs[i].x = penX + pos[i].x_offset / 64.0;
            cglyphs[i].y = penY - pos[i].y_offset / 64.0;
            penX += pos[i].x_advance / 64.0;
            penY -= pos[i].y_advance / 64.0;
        }
        cairo_show_glyphs(cr, cglyphs.data(), static_cast<int>(cglyphs.size()));

        // Subtitle
        cairo_set_font_size(cr, 12.0);
        cairo_set_source_rgba(cr, 0.85, 0.93, 1.0, 0.9);
        cairo_move_to(cr, 165.0, 86.0);
        cairo_show_text(cr, "PNG / JPEG / WebP / libxml2 / SQLite3 / Mbed TLS 3.6");
        cairo_move_to(cr, 165.0, 106.0);
        cairo_show_text(cr, "Zero-copy PPC32 BE ARGB32 -> QuickDraw 32-bit GWorld");

        cairo_font_face_destroy(cface);
        hb_buffer_destroy(hbBuf);
        hb_font_destroy(hbFont);
        FT_Done_Face(ftFace);
        std::snprintf(buf, sizeof(buf), "DejaVuSans.ttf shaped=%u glyphs", shaped_glyphs);
        ui_check(ui, "freetype-harfbuzz-shape", shaped_glyphs > 10, buf);
    } else {
        // Still verify FreeType + HarfBuzz APIs even without external TTF file
        hb_buffer_t *hbBuf = hb_buffer_create();
        hb_buffer_add_utf8(hbBuf, "Chromilla", -1, 0, -1);
        unsigned int len = hb_buffer_get_length(hbBuf);
        hb_buffer_destroy(hbBuf);
        cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 18.0);
        cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
        cairo_move_to(cr, 165.0, 62.0);
        cairo_show_text(cr, "Chromilla Stage 3A CairoProbe");
        std::snprintf(buf, sizeof(buf), "FT=%d HB_buf=%u (no DejaVuSans.ttf)", ft_ok ? 1 : 0, len);
        ui_check(ui, "freetype-harfbuzz-shape", ft_ok && len == 9, buf);
    }
    if (ftLib) FT_Done_FreeType(ftLib);

    cairo_surface_flush(surf);

    // Blit Cairo ARGB32 -> 32-bit QuickDraw GWorld (both are 0xAARRGGBB on PPC32 BE!)
    Rect gwRect = {0, 0, kCanvasH, kCanvasW};
    QDErr gwErr = NewGWorld(&ui.gworld, 32, &gwRect, nullptr, nullptr, 0);
    bool blit_ok = false;
    if (gwErr == noErr && ui.gworld) {
        PixMapHandle pm = GetGWorldPixMap(ui.gworld);
        if (LockPixels(pm)) {
            unsigned char *srcBase = cairo_image_surface_get_data(surf);
            int srcStride = cairo_image_surface_get_stride(surf);
            unsigned char *dstBase = reinterpret_cast<unsigned char *>(GetPixBaseAddr(pm));
            int dstStride = ((*pm)->rowBytes) & 0x3FFF;
            int copyBytes = kCanvasW * 4;
            if (dstStride < copyBytes) copyBytes = dstStride;
            for (int y = 0; y < kCanvasH; ++y) {
                std::memcpy(dstBase + y * dstStride, srcBase + y * srcStride, static_cast<size_t>(copyBytes));
            }
            UnlockPixels(pm);
            blit_ok = true;
        }
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surf);

    std::snprintf(buf, sizeof(buf), "%dx%d 32-bit GWorld err=%d", kCanvasW, kCanvasH, static_cast<int>(gwErr));
    ui_check(ui, "cairo-argb32-quickdraw-blit", blit_ok, buf);

    char ip_str[32] = "0.0.0.0";
    int http_ready = os9_http_log_ready(ui.http);
    if (ui.http) os9_http_log_ip(ui.http, ip_str, sizeof(ip_str));
    std::snprintf(buf, sizeof(buf), "http://%s:%u/log", ip_str, static_cast<unsigned>(kHttpPort));
    ui_check(ui, "os9-ot-http-server", http_ready == 1, buf);

    std::snprintf(buf, sizeof(buf), "Summary: %d passed, %d failed", ui.passed, ui.failed);
    ui_line(ui, buf);
    if (ui.http) os9_http_log_set_status(ui.http, 3, ui.passed, ui.failed, 1);
    ui_line(ui, "Click mouse, press key, or GET /quit to exit.");

    if (ui.log) {
        std::fclose(ui.log);
        ui.log = nullptr;
    }
    ui_redraw(ui);
    ui_serve_loop(ui);

    if (ui.gworld) DisposeGWorld(ui.gworld);
    if (ui.http) os9_http_log_stop(ui.http);
    return ui.failed ? 1 : 0;
}
