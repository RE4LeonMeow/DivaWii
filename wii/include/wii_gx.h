#ifndef WII_GX_H
#define WII_GX_H
#include <stdint.h>
#include <gccore.h>
#include <psprecomp/render.h>

void gx_start(GXRModeObj *mode);
void gx_flip(void);                    /* the game shows what it has drawn */
void gx_stop(void);                    /* nothing more goes to the TV */
void gx_report(void);
void gx_shot(const char *folder);       /* save the next frame, and list its draws in the log */
void gx_photo(const char *folder);      /* the next frame, for the player to keep */
int  gx_photo_waits(void);
extern int gx_listing;
uint32_t gx_gpu_us(void);              /* how long the GPU went on after the last frame's last draw */

/* For the drawing code in ge_gx.inc. */
void gx_begin_draws(void);
int  gx_texture(const psp_draw_state *st, uint32_t clut_id);   /* loads it as texture 0; 0 if there is none */
void gx_state(const psp_draw_state *st, int textured);
void gx_ortho(void);
uint32_t gx_frame(void);

/* Vertices that stay the same (keep.c). */
typedef struct { uint32_t at, count; int stride, tex_off, col_off, pos_off, bones, textured; } keep_shape;
void keep_start(void);
int  keep_draw(const keep_shape *s, uint8_t prim, uint32_t vt, uint32_t white, const float *bone);
void keep_report(void);
extern uint32_t gx_odd;                /* draws in a way nothing here does */
#endif
