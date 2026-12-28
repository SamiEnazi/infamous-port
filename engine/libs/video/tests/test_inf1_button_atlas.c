/* The first game's page of prompts (inf1_button_atlas.inc): what is not the page is left alone, and what is drawn stays inside the
 * buttons' places. PS3_BUTTON_PAGE names a file with the page's stored blocks from the player's own copy (131,072 bytes): then
 * it is recognised, replaced for a keyboard and an Xbox pad, and the original stays for a PlayStation one.
 *
 *   cc -std=gnu17 -Wall -Wextra -DPS3_TITLE_INF2=0 -I include -I libs/video -o /tmp/t \
 *      libs/video/tests/test_inf1_button_atlas.c libs/video/rsx_button_icons.c -lm && /tmp/t
 */
#include "rsx_button_icons.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
enum { BLOCKS = 512 / 4 * (256 / 4) * 16, BYTES = 512 * 256 * 4 };

int main(void)
{
    uint8_t* blocks = (uint8_t*)calloc(1, BLOCKS), * px = (uint8_t*)malloc(BYTES);
    uint32_t w = 0, h = 0;
    if (!blocks || !px) return 2;
    CHECK(rsx_button_icons_image(0x88, 512, 256, blocks, BLOCKS) == 0);
    rsx_button_icons_image_size(PS3_BTNIMG_PAGE, &w, &h);
    CHECK(w == 512 && h == 256);

    for (int mode = PS3_ICONS_XBOX; mode <= PS3_ICONS_KEYBOARD; mode++) {
        memset(px, 0x55, BYTES);
        rsx_button_icons_draw(px, 2048, mode, NULL, 1);
        int title = 0, face = 0;                         /* upright: the title at the top stays, the Cross' place changed */
        for (int y = 0; y < 100; y++) for (int x = 0; x < 407; x++) title += px[(y * 512 + x) * 4 + 3] != 0x55;
        for (int y = 166; y < 210; y++) for (int x = 224; x < 268; x++) face += px[(y * 512 + x) * 4 + 3] == 255;
        CHECK(title == 0 && face > 1000);
    }

    const char* own = getenv("PS3_BUTTON_PAGE");
    FILE* f = own && *own ? fopen(own, "rb") : NULL;
    if (f) {
        CHECK(fread(blocks, 1, BLOCKS, f) == BLOCKS);
        fclose(f);
        CHECK(rsx_button_icons_image(0x88, 512, 256, blocks, BLOCKS) == PS3_BTNIMG_PAGE);
        CHECK(rsx_button_icons_image(0x88, 512, 256, blocks, BLOCKS - 1) == 0);
        CHECK(rsx_button_icons_image(0x86, 512, 256, blocks, BLOCKS) == 0);
        for (int mode = PS3_ICONS_PLAYSTATION; mode <= PS3_ICONS_KEYBOARD; mode++) {
            ps3_button_icons_set_mode(mode);
            rsx_button_icons_frame();
            CHECK(rsx_button_icons_image_draw(PS3_BTNIMG_PAGE, px) == (mode != PS3_ICONS_PLAYSTATION));
        }
    }
    if (fails) return 1;
    printf("inf1 button page: all passed%s\n", f ? "" : " (without the page itself)");
    return 0;
}
