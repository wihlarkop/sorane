#include "lvgl.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static lv_obj_t *ta; static const char *result; static int cancelled;
static lv_indev_t *pointer; static lv_point_t point; static lv_indev_state_t next_state;
static void read_pointer(lv_indev_t *i, lv_indev_data_t *d){ (void)i; d->point=point; d->state=next_state; next_state=LV_INDEV_STATE_RELEASED; }
static void key_cb(lv_event_t *e){
  lv_event_code_t code=lv_event_get_code(e);
  if(code==LV_EVENT_LONG_PRESSED){ lv_textarea_set_text(ta, ""); return; }
  if(code!=LV_EVENT_CLICKED) return;
  const char *key=lv_event_get_user_data(e);
  if(!strcmp(key,"<")) lv_textarea_delete_char(ta);
  else lv_textarea_add_text(ta,key);
}
static void done(const char *s){ result=s; cancelled=s==NULL; }
static void finish_confirm(void){ done(lv_textarea_get_text(ta)); }
static void finish_cancel(void){ done(NULL); }
static void click(lv_obj_t *b){ lv_area_t a; lv_obj_get_coords(b,&a); point.x=(a.x1+a.x2)/2; point.y=(a.y1+a.y2)/2; next_state=LV_INDEV_STATE_PRESSED; lv_indev_read(pointer); next_state=LV_INDEV_STATE_RELEASED; lv_indev_read(pointer); }
int main(void){
 lv_init(); lv_display_create(360,360);
 lv_obj_t *root=lv_screen_active(); ta=lv_textarea_create(root); lv_textarea_set_one_line(ta,true); lv_obj_set_pos(ta,20,20); lv_obj_set_size(ta,220,40);
 lv_obj_t *back=lv_button_create(root),*letter=lv_button_create(root); lv_obj_set_pos(back,20,80); lv_obj_set_size(back,50,40); lv_obj_set_pos(letter,80,80); lv_obj_set_size(letter,50,40);
 lv_obj_add_event_cb(back,key_cb,LV_EVENT_ALL,"<"); lv_obj_add_event_cb(letter,key_cb,LV_EVENT_ALL,"x");
 lv_group_t *group=lv_group_create(); lv_group_add_obj(group,ta); lv_group_add_obj(group,back); lv_group_add_obj(group,letter); lv_group_focus_obj(ta);
 pointer=lv_indev_create(); lv_indev_set_type(pointer,LV_INDEV_TYPE_POINTER); lv_indev_set_group(pointer,group); lv_indev_set_read_cb(pointer,read_pointer);
#ifdef FIXED
 lv_obj_add_state(ta,LV_STATE_FOCUSED); lv_obj_remove_flag(back,LV_OBJ_FLAG_CLICK_FOCUSABLE); lv_obj_remove_flag(letter,LV_OBJ_FLAG_CLICK_FOCUSABLE);
#endif
 lv_textarea_set_text(ta,"ab"); click(back); assert(!strcmp(lv_textarea_get_text(ta),"a")); assert(lv_obj_has_state(ta,LV_STATE_FOCUSED));
 click(back); assert(!strcmp(lv_textarea_get_text(ta),"")); click(back); assert(!strcmp(lv_textarea_get_text(ta),""));
 click(letter); assert(!strcmp(lv_textarea_get_text(ta),"x")); assert(lv_obj_has_state(ta,LV_STATE_FOCUSED));
 lv_obj_send_event(back,LV_EVENT_LONG_PRESSED,NULL); assert(!strcmp(lv_textarea_get_text(ta),"")); click(letter); assert(!strcmp(lv_textarea_get_text(ta),"x"));
 finish_confirm(); assert(!cancelled && result && !strcmp(result,"x")); finish_cancel(); assert(cancelled && result==NULL);
 puts("LVGL 9.2.2 pointer/focus/textarea scenarios passed"); return 0;
}