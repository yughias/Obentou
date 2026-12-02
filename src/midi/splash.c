#include "midi/midi_internal.h"

#include "font8x8_basic.h"

#include <stdlib.h>
#include <string.h>

static void put_pixel(splash_t* s, int x, int y, u8 c){
    if(x < 0 || y < 0 || x >= s->width || y >= s->height)
        return;
    s->pixels[y * s->width + x] = c;
}

static void draw_char(splash_t* s, int x, int y, char ch, int scale){
    unsigned char c = (unsigned char)ch;
    if(c >= 128)
        c = '?';
    for(int row = 0; row < 8; row++){
        u8 bits = font8x8_basic[c][row];
        for(int col = 0; col < 8; col++){
            if(!(bits & (1 << col)))
                continue;
            for(int dy = 0; dy < scale; dy++)
                for(int dx = 0; dx < scale; dx++)
                    put_pixel(s, x + col * scale + dx, y + row * scale + dy, 1);
        }
    }
}

static void draw_text_centered(splash_t* s, int y, const char* text, int len, int scale){
    int w = len * 8 * scale;
    int x = (s->width - w) / 2;
    // keep the text aligned to the tile grid, it saves a lot of tiles
    x &= ~7;
    for(int i = 0; i < len; i++)
        draw_char(s, x + i * 8 * scale, y, text[i], scale);
}

static void draw_hline(splash_t* s, int x0, int x1, int y){
    for(int x = x0; x <= x1; x++)
        put_pixel(s, x, y, 1);
}

static void draw_vline(splash_t* s, int x, int y0, int y1){
    for(int y = y0; y <= y1; y++)
        put_pixel(s, x, y, 1);
}

void splash_create(splash_t* s, int width, int height, const char* title){
    memset(s, 0, sizeof(*s));
    s->width = width;
    s->height = height;
    s->pixels = calloc(width * height, 1);

    // border
    draw_hline(s, 3, width - 4, 3);
    draw_hline(s, 3, width - 4, height - 4);
    draw_vline(s, 3, 3, height - 4);
    draw_vline(s, width - 4, 3, height - 4);

    // wrap the title in at most 3 lines
    int max_chars = width / 8 - 2;
    char lines[3][64] = {{0}};
    int n_lines = 0;
    const char* p = title ? title : "";
    while(*p && n_lines < 3){
        while(*p == ' ')
            p++;
        int len = (int)strlen(p);
        if(len > max_chars){
            len = max_chars;
            // break on a space if possible
            for(int i = max_chars; i > max_chars / 2; i--){
                if(p[i] == ' '){
                    len = i;
                    break;
                }
            }
        }
        if(len > 63)
            len = 63;
        if(len == 0)
            break;
        memcpy(lines[n_lines], p, len);
        lines[n_lines][len] = 0;
        n_lines++;
        p += len;
    }

    int big_scale = width >= 7 * 16 + 16 ? 2 : 1;
    int content_h = 8 * big_scale + 8 + 8 + 16 + n_lines * 8;
    int y = ((height - content_h) / 2) & ~7;

    draw_text_centered(s, y, "OBENTOU", 7, big_scale);
    y += 8 * big_scale + 8;
    draw_text_centered(s, y, "MIDI PLAYER", 11, 1);
    y += 8 + 4;
    draw_hline(s, width / 2 - 44, width / 2 + 43, y);
    y += 12;
    for(int i = 0; i < n_lines; i++){
        draw_text_centered(s, y, lines[i], (int)strlen(lines[i]), 1);
        y += 8;
    }
}

void splash_tileize(splash_t* s){
    s->cols = s->width / 8;
    s->rows = s->height / 8;
    free(s->map);
    free(s->tiles);
    s->map = calloc(s->cols * s->rows, sizeof(u16));
    s->tiles = calloc(s->cols * s->rows + 1, 8);
    s->n_tiles = 1; // tile 0 is blank

    for(int ty = 0; ty < s->rows; ty++){
        for(int tx = 0; tx < s->cols; tx++){
            u8 tile[8];
            for(int r = 0; r < 8; r++){
                u8 b = 0;
                for(int c = 0; c < 8; c++)
                    b |= splash_pixel(s, tx * 8 + c, ty * 8 + r) << (7 - c);
                tile[r] = b;
            }
            int idx = -1;
            for(int i = 0; i < s->n_tiles; i++){
                if(!memcmp(s->tiles[i], tile, 8)){
                    idx = i;
                    break;
                }
            }
            if(idx < 0){
                idx = s->n_tiles++;
                memcpy(s->tiles[idx], tile, 8);
            }
            s->map[ty * s->cols + tx] = idx;
        }
    }
}

void splash_free(splash_t* s){
    free(s->pixels);
    free(s->map);
    free(s->tiles);
    memset(s, 0, sizeof(*s));
}
