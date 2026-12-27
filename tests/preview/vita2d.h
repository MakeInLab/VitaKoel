// Simulation des commandes de dessin de screen.cpp pour examiner la mise en page.
// Utilisée uniquement lors du rendu sur PC. Ne fait pas partie du VPK.
#pragma once
#include <cairo-ft.h>
#include <cassert>
#include <cmath>

#define RGBA8(r,g,b,a) (((r)<<16) | ((g)<<8) | (b))
using vita2d_texture = cairo_surface_t;
using vita2d_font = cairo_font_face_t;
using vita2d_pgf = void;
inline cairo_surface_t *surface;
inline cairo_t *ctx;
inline FT_Library ft;
inline unsigned background;
inline int vita2d_init() {
    surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24,960,544);
    ctx = cairo_create(surface);
    return FT_Init_FreeType(&ft);
}
inline void color(unsigned c) {
    cairo_set_source_rgb(ctx,(c>>16)/255.,((c>>8)&255)/255.,(c&255)/255.);
}
inline void vita2d_set_clear_color(unsigned c) { background=c; }
inline void vita2d_clear_screen() { color(background); cairo_paint(ctx); }
inline void vita2d_draw_rectangle(int x,int y,int w,int h,unsigned c) {
    color(c); cairo_rectangle(ctx,x,y,w,h); cairo_fill(ctx);
}
inline void vita2d_draw_fill_circle(int x,int y,int r,unsigned c) {
    color(c); cairo_arc(ctx,x,y,r,0,2*M_PI); cairo_fill(ctx);
}
inline void vita2d_draw_line(int x,int y,int a,int b,unsigned c) {
    color(c); cairo_set_line_width(ctx,1); cairo_move_to(ctx,x+.5,y+.5);
    cairo_line_to(ctx,a+.5,b+.5); cairo_stroke(ctx);
}
inline vita2d_texture *vita2d_load_PNG_file(const char *file) {
    auto t = cairo_image_surface_create_from_png(file+6);
    assert(cairo_surface_status(t)==CAIRO_STATUS_SUCCESS);
    return t;
}
inline cairo_user_data_key_t rawRgba;
inline void vita2d_draw_texture(vita2d_texture *t,int x,int y) {
    if (!cairo_surface_get_user_data(t,&rawRgba)) {
        cairo_set_source_surface(ctx,t,x,y); cairo_paint(ctx);
        return;
    }
    // Les textures en mémoire de VitaKoel sont RGBA. Cairo attend du
    // ARGB32 prémultiplié. Garder les données originales pour le cache.
    int w=cairo_image_surface_get_width(t), h=cairo_image_surface_get_height(t);
    auto converted=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h);
    auto *p=cairo_image_surface_get_data(t);
    auto *out=reinterpret_cast<unsigned *>(cairo_image_surface_get_data(converted));
    for (int i=0;i<w*h;++i,p+=4) {
        unsigned a=p[3];
        out[i]=(a<<24) | ((p[0]*a/255)<<16) | ((p[1]*a/255)<<8) | (p[2]*a/255);
    }
    cairo_surface_mark_dirty(converted);
    cairo_save(ctx);
    cairo_set_source_surface(ctx,converted,x,y);
    cairo_paint(ctx);
    cairo_restore(ctx);
    cairo_surface_destroy(converted);
}
inline void vita2d_free_texture(vita2d_texture *t) { cairo_surface_destroy(t); }
inline vita2d_font *vita2d_load_font_file(const char *file) {
    static cairo_user_data_key_t key;
    FT_Face face;
    if (FT_New_Face(ft,file+6,0,&face)) return nullptr;
    auto f = cairo_ft_font_face_create_for_ft_face(face,0);
    cairo_font_face_set_user_data(f,&key,face,[](void *v){ FT_Done_Face((FT_Face)v); });
    return f;
}
inline void vita2d_free_font(vita2d_font *font) { cairo_font_face_destroy(font); }
inline int vita2d_font_text_width(vita2d_font *font,int size,const char *s) {
    cairo_set_font_face(ctx,font); cairo_set_font_size(ctx,size);
    cairo_text_extents_t ext;
    cairo_text_extents(ctx,s,&ext);
    return ext.x_advance;
}
inline void vita2d_font_draw_text(vita2d_font *font,int x,int y,unsigned c,int size,const char *s) {
    color(c); cairo_set_font_face(ctx,font); cairo_set_font_size(ctx,size);
    cairo_move_to(ctx,x,y); cairo_show_text(ctx,s);
}
inline void vita2d_fini() {
    cairo_destroy(ctx); cairo_surface_destroy(surface);
    cairo_debug_reset_static_data(); FT_Done_FreeType(ft);
}
// Simuler un GPU qui conserve les sommets jusqu’à la synchronisation.
inline bool pendingFrame=false;
inline void vita2d_start_drawing() { assert(!pendingFrame); }
inline void vita2d_end_drawing() { pendingFrame=true; }
inline void vita2d_wait_rendering_done() { pendingFrame=false; }
inline void vita2d_common_dialog_update() {}
inline void vita2d_swap_buffers() {}
inline void *vita2d_load_default_pgf() { return nullptr; }
inline int vita2d_pgf_text_width(...) { return 0; }
inline void vita2d_pgf_draw_text(...) {}
inline void vita2d_free_pgf(...) {}


inline vita2d_texture *vita2d_create_empty_texture(int w,int h) {
    auto t=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h);
    cairo_surface_set_user_data(t,&rawRgba,t,nullptr);
    return t;
}
inline void *vita2d_texture_get_datap(vita2d_texture *t) {
    return cairo_image_surface_get_data(t);
}
inline void vita2d_draw_texture_scale(vita2d_texture *t,int x,int y,float sx,float sy) {
    cairo_save(ctx);
    cairo_translate(ctx,x,y);
    cairo_scale(ctx,sx,sy);
    vita2d_draw_texture(t,0,0);
    cairo_restore(ctx);
}

inline void vita2d_draw_texture_part(vita2d_texture *t,int x,int y,int u,int v,int w,int h) {
    cairo_save(ctx);
    cairo_rectangle(ctx,x,y,w,h);
    cairo_clip(ctx);
    vita2d_draw_texture(t,x-u,y-v);
    cairo_restore(ctx);
}
