// La interfaz del decodificador JPEG de la ROM del ESP32, hecha con libjpeg.
#pragma once
#include <cstdio>
#include <vector>
#include <jpeglib.h>
typedef unsigned int UINT; typedef unsigned char BYTE; typedef unsigned short WORD;
enum JRESULT { JDR_OK, JDR_INTR, JDR_INP };
struct JRECT { WORD left, right, top, bottom; };
struct JDEC { UINT width, height; BYTE msx, msy; void* device; std::vector<BYTE> px; };
inline JRESULT jd_prepare(JDEC* j, UINT (*lee)(JDEC*, BYTE*, UINT), void*, UINT, void* dev) {
    j->device = dev; std::vector<BYTE> d; BYTE b[512]; while (UINT n = lee(j, b, 512)) d.insert(d.end(), b, b + n);
    jpeg_decompress_struct c; jpeg_error_mgr e; c.err = jpeg_std_error(&e); jpeg_create_decompress(&c); jpeg_mem_src(&c, d.data(), d.size());
    if (jpeg_read_header(&c, TRUE) != JPEG_HEADER_OK) return JDR_INP;
    j->msx = c.comp_info[0].h_samp_factor; j->msy = c.comp_info[0].v_samp_factor; c.out_color_space = JCS_RGB; jpeg_start_decompress(&c);
    j->width = c.output_width; j->height = c.output_height; j->px.resize(j->width * j->height * 3);
    while (c.output_scanline < c.output_height) { BYTE* r = &j->px[c.output_scanline * j->width * 3]; jpeg_read_scanlines(&c, &r, 1); }
    jpeg_finish_decompress(&c); jpeg_destroy_decompress(&c); return JDR_OK;
}
inline JRESULT jd_decomp(JDEC* j, UINT (*sale)(JDEC*, void*, JRECT*), BYTE) {
    int w = j->msx * 8, h = j->msy * 8; std::vector<BYTE> b(w * h * 3);
    for (int y = 0; y < (int)j->height; y += h) for (int x = 0; x < (int)j->width; x += w) {
        for (int k = 0; k < h; k++) memcpy(&b[k * w * 3], &j->px[((y + k) * j->width + x) * 3], w * 3);
        JRECT r = {(WORD)x, (WORD)(x + w - 1), (WORD)y, (WORD)(y + h - 1)}; if (!sale(j, b.data(), &r)) return JDR_INTR;
    }
    return JDR_OK;
}
