"""Actual font AA control and invariant bottom-edge tools gesture.
SPDX-License-Identifier: Apache-2.0
"""
from pathlib import Path
import re,subprocess,tempfile
from home_cover_cache_host_test import function
ROOT=Path(__file__).resolve().parents[1]
book=ROOT/'main/apps/app_book.c'
s=book.read_text()
unit=r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct {int x,y,width,height;} EpdRect;
typedef struct {uint8_t count;} cst836u_touch_t;
typedef struct {bool consumed,user_activity,request_back_ripple;int64_t now_ms;const cst836u_touch_t *touch;} app_ctx_t;
typedef enum {UI_GESTURE_SWIPE_U,UI_GESTURE_SWIPE_D,UI_GESTURE_SWIPE_L,UI_GESTURE_SWIPE_R,UI_GESTURE_TAP,UI_GESTURE_CANCEL,UI_GESTURE_PRESS,UI_GESTURE_MOVE} ui_gesture_type_t;
typedef struct {ui_gesture_type_t type;unsigned x0,y0,x,y;int64_t hold_ms;} ui_gesture_event_t;
typedef enum {APP_REDRAW_NONE,APP_REDRAW_PAGE} app_redraw_t;
enum {READING,SHELF,READER_PANEL_NONE,READER_PANEL_TOOLS,READER_PANEL_FONT_SETTINGS,READER_PANEL_LAYOUT_SETTINGS,READER_PANEL_BACKGROUND_PREVIEW};
#define UI_LOCK_WIDTH 684
#define UI_LOCK_HEIGHT 1216
static int s_view=READING,s_reader_panel=READER_PANEL_NONE,s_reader_slider=3,s_pressed_control=2;
static char *s_text="text";
static bool s_clear_confirm,s_scan_pending,s_reader_swipe_fired,s_reader_return_home;
static struct {bool pending;} s_reader_tap;
static int64_t s_stats_activity_ms,s_reader_notice_until;
static unsigned invalidations,haptics;
static void invalidate_prep(void){++invalidations;}
static int metalio_haptic_click(void){++haptics;return 0;}
static bool locked,aa=true,raster_aa=true,save_fail;
static void lock_draw(void){assert(!locked);locked=true;}
static void unlock_draw(void){assert(locked);locked=false;}
static bool app_settings_book_antialias(void){return aa;}
static bool vertical_book;
static bool app_settings_book_vertical(void){return vertical_book;}
static bool app_settings_set_book_antialias(bool on){assert(locked);if(save_fail)return false;aa=on;return true;}
static void ttf_set_antialias(bool on){assert(locked);raster_aa=on;}
static bool ui_rect_hit(EpdRect r,int x,int y){return x>=r.x&&x<r.x+r.width&&y>=r.y&&y<r.y+r.height;}
static char s_reader_notice[64];
static void copy_text(char *to,size_t cap,const char *from){snprintf(to,cap,"%s",from);}
static int64_t esp_timer_get_time(void){return 1000000;}
'''
unit+='static unsigned font_scale=100;\nstatic unsigned app_settings_system_font_size(void){return font_scale;}\n'
unit+=function('reader_ui_extra',book)+'\n'+function('reader_font_card',book)+'\n'
for name in ['s_font_card','s_weight_card','s_bookfont_card','s_layout_card','s_rule_card','s_antialias_card']:
 unit+=re.search(r'^#define '+name+r' .*',s,re.M)[0]+'\n'
unit+=function('reader_swipe_direction',book)+'\n'+function('reader_close_swipe',book)+'\n'+function('reader_live_flick_dir',book)+'\n'
action=function('reader_panel_action',book)
a=action.index('        if (ui_rect_hit(s_antialias_card, x, y)) {')
b=action.index('        if (ui_rect_hit(layout, x, y)) {',a)
unit+='static app_redraw_t tap_aa(int x,int y){\n'+action[a:b]+'return APP_REDRAW_NONE;}\n'
unit+=r'''
static void reset(app_ctx_t *ctx){
 s_view=READING;s_text="text";s_reader_panel=READER_PANEL_NONE;s_clear_confirm=s_scan_pending=false;
 s_reader_swipe_fired=false;s_reader_return_home=true;
 s_reader_tap.pending=true;s_reader_slider=3;s_pressed_control=2;invalidations=0;haptics=0;
 *ctx=(app_ctx_t){.now_ms=2200};
}
int main(void){
 app_ctx_t ctx;ui_gesture_event_t e={.type=UI_GESTURE_SWIPE_U,.x0=342,.y0=1160,.x=342,.y=980,.hold_ms=140};
 reset(&ctx);assert(reader_close_swipe(&ctx,&e));
 assert(s_reader_swipe_fired&&s_reader_panel==READER_PANEL_NONE&&!s_reader_tap.pending&&s_reader_slider==-1&&s_pressed_control==-1);
 assert(ctx.user_activity&&ctx.request_back_ripple&&s_stats_activity_ms==2200&&haptics==1);
 // Works while bottom toolbar is open too, but not while deeper sheets/pickers are open.
 reset(&ctx);s_reader_panel=READER_PANEL_TOOLS;assert(reader_close_swipe(&ctx,&e));
 for(int panel=READER_PANEL_FONT_SETTINGS;panel<=READER_PANEL_BACKGROUND_PREVIEW;++panel){reset(&ctx);s_reader_panel=panel;assert(!reader_close_swipe(&ctx,&e));}
 // Live MOVE upward drag >= 88px and fast CANCEL flick >= 56px from bottom 140px trigger close.
 reset(&ctx);e=(ui_gesture_event_t){.type=UI_GESTURE_MOVE,.x0=342,.y0=1180,.x=350,.y=1085,.hold_ms=90};
 assert(reader_close_swipe(&ctx,&e));
 reset(&ctx);e=(ui_gesture_event_t){.type=UI_GESTURE_CANCEL,.x0=342,.y0=1180,.x=345,.y=1115,.hold_ms=150};
 assert(reader_close_swipe(&ctx,&e));
 // Non-bottom origin rejected.
 e=(ui_gesture_event_t){.type=UI_GESTURE_SWIPE_U,.x0=342,.y0=1075,.x=342,.y=900,.hold_ms=140};
 reset(&ctx);assert(!reader_close_swipe(&ctx,&e));
 // Live horizontal page flick triggers at >=56px on MOVE and >=48px on fast CANCEL.
 reset(&ctx);e=(ui_gesture_event_t){.type=UI_GESTURE_MOVE,.x0=400,.y0=600,.x=340,.y=610,.hold_ms=60};
 assert(reader_live_flick_dir(&ctx,&e,false)==1);
 e=(ui_gesture_event_t){.type=UI_GESTURE_MOVE,.x0=300,.y0=600,.x=360,.y=605,.hold_ms=60};
 assert(reader_live_flick_dir(&ctx,&e,false)==-1);
 e=(ui_gesture_event_t){.type=UI_GESTURE_CANCEL,.x0=400,.y0=600,.x=350,.y=605,.hold_ms=110};
 assert(reader_live_flick_dir(&ctx,&e,false)==1);
 // Short 30px jitter does NOT trigger a flick.
 e=(ui_gesture_event_t){.type=UI_GESTURE_MOVE,.x0=400,.y0=600,.x=370,.y=600,.hold_ms=50};
 assert(reader_live_flick_dir(&ctx,&e,false)==0);
 // Bottom-edge upward flick in vertical mode yields to close-book instead of turning page.
 e=(ui_gesture_event_t){.type=UI_GESTURE_MOVE,.x0=342,.y0=1180,.x=342,.y=1100,.hold_ms=80};
 assert(reader_live_flick_dir(&ctx,&e,true)==0);
 const EpdRect cards[]={s_font_card,s_weight_card,s_bookfont_card,s_layout_card,s_rule_card,s_antialias_card};
 for(unsigned i=0;i<6;++i){EpdRect r=cards[i];assert(r.x>=36&&r.y>=580&&r.x+r.width<=648&&r.y+r.height<1141);
  for(unsigned j=0;j<i;++j){EpdRect q=cards[j];assert(r.x+r.width<=q.x||q.x+q.width<=r.x||r.y+r.height<=q.y||q.y+q.height<=r.y);}}
 assert(aa&&raster_aa);assert(tap_aa(400,1090)==APP_REDRAW_PAGE&&!aa&&!raster_aa&&!locked);
 save_fail=true;assert(tap_aa(400,1090)==APP_REDRAW_PAGE&&!aa&&!raster_aa&&!locked&&s_reader_notice_until==2800);
 save_fail=false;assert(tap_aa(400,1090)==APP_REDRAW_PAGE&&aa&&raster_aa&&!locked);
 assert(tap_aa(341,1090)==APP_REDRAW_NONE&&tap_aa(650,1090)==APP_REDRAW_NONE);
 puts("PASS: AA row hit bounds, phone-style bottom-edge swipe-up close book, and responsive 56px live page flicks");
}
'''
assert 'if (reader_close_swipe(ctx, ev)) return reader_return(ctx);' in function('gesture_event',book)
with tempfile.TemporaryDirectory(dir=ROOT/'build') as folder:
 p=Path(folder);(p/'test.c').write_text(unit)
 subprocess.run(['cc','-std=gnu11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(p/'test.c'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
