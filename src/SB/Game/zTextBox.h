#ifndef ZTEXTBOX_H
#define ZTEXTBOX_H

#include "xDynAsset.h"
#include "xFont.h"
#include "xScene.h"
#include "xTextAsset.h"

#include <rwcore.h>

struct ztextbox : xBase
{
    /*
    struct asset_type : xDynAsset
    {
	uint32 text;
	basic_rect_0 bounds;
	uint32 font;
	_class_25 size;
	_class_29 space;
	color_type color;
	_class_1 inset;
	_enum_1 xjustify;
	_enum_2 yjustify;
	_enum_3 expand;
	float32 max_height;
	_class_14 backdrop;
	color_type shadowColor;
	float32 shadowOffsetX;
	float32 shadowOffsetY;
    };
     */
    struct asset_type : xDynAsset
    {
        struct color_type
        {
            U8 r;
            U8 g;
            U8 b;
            U8 a;
        };

        U32 text;
        basic_rect<F32> bounds;
        U32 font;
        struct
        {
            F32 width;
            F32 height;
        } size;
        struct
        {
            F32 x;
            F32 y;
        } space;
        color_type color;
        struct
        {
            F32 left;
            F32 top;
            F32 right;
            F32 bottom;
        } inset;
        enum
        {
            XJ_LEFT,
            XJ_CENTER,
            XJ_RIGHT
        } xjustify;
        enum
        {
            YJ_TOP,
            YJ_CENTER,
            YJ_BOTTOM
        } yjustify;
        enum
        {
            EX_UP,
            EX_CENTER,
            EX_DOWN,
            MAX_EX
        } expand;
        F32 max_height;
        struct
        {
            U32 type;
            color_type color;
            U32 texture;
            F32 borderU;
            F32 borderV;
            F32 borderWidth;
            F32 borderHeight;
        } backdrop;
        color_type shadowColor;
        F32 shadowOffsetX;
        F32 shadowOffsetY;
    };

    struct
    {
        bool active : 1;
        bool dirty : 1;
        bool show_backdrop : 1;
        bool skipFrame : 1;
    } flag;
    asset_type* asset;
    xtextbox tb;
    const char* segments[16];
    U32 segments_size;
    ztextbox* next;
    ztextbox* prev;
    RwRaster* bgtex;

    static void init();
    static void load(xBase& data, xDynAsset& asset, size_t);
    static void update_all(xScene& s, F32 dt);
    static void render_all();

    void load(const asset_type& a);
    void update(xScene&, F32)
    {
    }
    void reset();
    void render();
    void render_backdrop();
    void activate(bool skipFirstFrame);
    void deactivate();
    void set_text(const char* s);
    void set_text(U32 id);
    void add_text(const char* s);
    void add_text(U32 id)
    {
        if (!id)
        {
            return;
        }

        add_text(xTextFindString(id, NULL));
    }
    void clear_text();
    void refresh();
    void get_text(char* buffer, size_t buffer_size) const;
    bool visible();
};

#ifdef PLATFORM_PC
// Lays a box out from its asset and text as its first render does (iChallenges.cpp draws
// copies of a level's timer boxes).
void ztextbox_layout_pc(ztextbox& e);
// The first of the text boxes shown now; each one's next is the one after it.
const ztextbox* ztextbox_shown_pc();
#endif

#endif
