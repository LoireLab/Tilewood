#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <sys/inotify.h>
#include "posix.h"
#include "icon.h"

static int russian;
int tw_language(int mode){
    const char *lang = g_get_language_names()[0];
    russian = mode == 2 || (mode == 0 && !strncmp(lang,"ru",2) &&
        (!lang[2] || strchr("_-.@",lang[2])));
    return russian;
}
static GtkWidget *window,*canvas,*search;
static int fullscreen;
int tw_fullscreen(int on){
    if(on)gtk_window_fullscreen(GTK_WINDOW(window));
    else gtk_window_unfullscreen(GTK_WINDOW(window));
    return fullscreen=on;
}
static cairo_surface_t *frame;
static cairo_t *dc;
static int watch_fd=-1;
static guint watch_source;
static guint timer;
static GdkEvent *trigger;
static char *utf8(const U *s){
    gchar *v=g_utf16_to_utf8(s,-1,NULL,NULL,NULL);
    char *copy=strdup(v?v:"");
    g_free(v);return copy;
}
static int output(const char *text,U *out,size_t cap){
    if(!text || !*text)return 0;
    glong n=0;
    gunichar2 *s=g_utf8_to_utf16(text,-1,NULL,&n,NULL);
    if(!s || (size_t)n>=cap){g_free(s);return 0;}
    memcpy(out,s,n*2);g_free(s);return (int)n;
}
int tw_drives(U *out,size_t cap){
    size_t n=add_mount(out,cap,0,"/");
    GVolumeMonitor *monitor=g_volume_monitor_get();
    GList *mounts=g_volume_monitor_get_mounts(monitor);
    for(GList *it=mounts;it;it=it->next){
        GMount *mount=it->data;
        if(g_mount_is_shadowed(mount)) continue;
        GFile *root=g_mount_get_root(mount);
        char *path=g_file_get_path(root);
        if(path && strcmp(path,"/")) n=add_mount(out,cap,n,path);
        g_free(path);
        g_object_unref(root);
    }
    g_list_free_full(mounts,g_object_unref);
    g_object_unref(monitor);
    return (int)n;
}
static void step(void){while(gtk_events_pending())gtk_main_iteration_do(FALSE);}
static void title(uint64_t files,uint64_t bytes){
    char text[160];
    snprintf(text,sizeof text,(russian ? "Tilewood      %llu файлов      %llu МиБ      Esc" : "Tilewood      Files: %llu      %llu MiB      Esc"),(unsigned long long)files,(unsigned long long)(bytes>>20));
    if(busy!=1 && !progress_total)strcpy(text,"Tilewood");
    if(progress_total)snprintf(text,sizeof text,"Tilewood      %d%%      Esc",read_bar(1,0,processed,progress_total).percent);
    gtk_window_set_title(GTK_WINDOW(window),busy?text:"Tilewood");
    gtk_widget_queue_draw_area(canvas,0,height-39,width,39);
    gtk_widget_set_sensitive(search,!busy);
}
static void color(cairo_t *c,unsigned rgb){
    cairo_set_source_rgb(c,((rgb>>16)&255)/255.,((rgb>>8)&255)/255.,(rgb&255)/255.);
}
static void box(cairo_t *c,int x,int y,int w,int h,unsigned rgb,int border){
    color(c,rgb);
    cairo_rectangle(c,x,y,w,h);
    if(border){cairo_set_line_width(c,2);cairo_stroke(c);}else cairo_fill(c);
}
static PangoLayout *text_layout(cairo_t *c,const char *text,int style){
    PangoLayout *layout=pango_cairo_create_layout(c);
    PangoFontDescription *font=pango_font_description_from_string((style&3)?"Sans Semi-Bold":"Sans");
    int size[]={14,15,22,12};
    pango_font_description_set_absolute_size(font,size[style&3]*PANGO_SCALE);
    pango_layout_set_font_description(layout,font);
    pango_layout_set_single_paragraph_mode(layout,TRUE);
    pango_layout_set_text(layout,text,-1);
    pango_font_description_free(font);
    return layout;
}
void tw_scope(const U *s){
    char *v=utf8(s);
    if(g_strcmp0(v,gtk_entry_get_placeholder_text(GTK_ENTRY(search))))
        gtk_entry_set_placeholder_text(GTK_ENTRY(search),v);
    free(v);
}
void tw_stroke(int x,int y,const int *p,size_t n,unsigned rgb){
    cairo_save(dc);
    color(dc,surface(rgb));cairo_set_line_width(dc,1.35);
    int move=1;
    for(size_t i=0;i+1<n;i+=2){
        if(p[i]<0){move=1;continue;}
        if(move)cairo_move_to(dc,x+p[i],y+p[i+1]);
        else cairo_line_to(dc,x+p[i],y+p[i+1]);
        move=0;
    }
    cairo_stroke(dc);cairo_restore(dc);
}
int tw_measure(const U *s,int style){
    char *text=utf8(s);
    PangoLayout *layout=text_layout(dc,text,style);
    int width;
    pango_layout_get_pixel_size(layout,&width,NULL);
    g_object_unref(layout);free(text);
    return width;
}
static void label(cairo_t *c,int x,int y,int w,int h,const char *text,unsigned rgb,int style){
    if(w<=0||h<=0||!text)return;
    PangoLayout *layout=text_layout(c,text,style);
    pango_layout_set_width(layout,w*PANGO_SCALE);
    pango_layout_set_ellipsize(layout,style&16?PANGO_ELLIPSIZE_MIDDLE:PANGO_ELLIPSIZE_END);
    pango_layout_set_alignment(layout,style&8?PANGO_ALIGN_CENTER:style&4?PANGO_ALIGN_RIGHT:PANGO_ALIGN_LEFT);
    int height;
    pango_layout_get_pixel_size(layout,NULL,&height);
    color(c,rgb);cairo_move_to(c,x,y+(h-height)/2);pango_cairo_show_layout(c,layout);
    g_object_unref(layout);
}
static void ring(cairo_t *c,Hit r,unsigned rgb){
    if(r.w>0 && r.h>0)box(c,r.x+1,r.y+1,r.w-2,r.h-2,rgb,1);
}
static gboolean draw(GtkWidget *w,cairo_t *c,gpointer data){
    if(!frame)return FALSE;
    cairo_set_source_surface(c,frame,0,0);cairo_paint(c);
    for(int i=0;i<nhits;i++)if(selected(hits[i].id))ring(c,hits[i],surface(0x8be9d4));
    for(int i=0;i<npath;i++)ring(c,ancestors[i],dir_color);
    ring(c,tile_outline,file_color);
    if(busy || (status && *status))box(c,0,height-39,width-(busy?0:status_inset),39,surface(0x151f2f),0);
    if(status)label(c,22,height-38,width-44-(busy?210:status_inset),38,status,surface(0xe9f5ff),16);
    if(busy){
        ReadBar r=read_bar(width-44,tw_now()/10000,processed,progress_total);
        box(c,22,height-39,width-44,5,surface(0x26354a),0);
        box(c,22+r.x,height-39,r.span,5,surface(0x63e1c4),0);
        char text[80];
        if(r.percent>=0)snprintf(text,sizeof text,"%d%%",r.percent);
        else if(busy!=1)text[0]=0;
        else snprintf(text,sizeof text,russian?"Файлов  %llu":"Files  %llu",(unsigned long long)processed);
        label(c,width-232,height-36,210,34,text,surface(0x8be9d4),5);
    }
    return TRUE;
}
void tw_theme(int theme,int split){
    splitter=split;
    gboolean dark=FALSE;gchar *name=NULL;
    g_object_get(gtk_settings_get_default(),"gtk-application-prefer-dark-theme",&dark,"gtk-theme-name",&name,NULL);
    light=theme==2 || (!theme && !dark && !(name && strstr(name,"dark")));
    g_free(name);
}
void tw_logo(int x,int y,int size){
    GdkPixbuf *icon=gtk_window_get_icon(GTK_WINDOW(window));
    if(!icon) return;
    cairo_save(dc);
    cairo_translate(dc,x,y);
    double scale=(double)size/gdk_pixbuf_get_width(icon);
    cairo_scale(dc,scale,scale);
    gdk_cairo_set_source_pixbuf(dc,icon,0,0);
    cairo_pattern_set_filter(cairo_get_source(dc),CAIRO_FILTER_BEST);
    cairo_paint(dc);
    cairo_restore(dc);
}
void tw_panel(int x,int y,int w,int h,int r,unsigned rgb){
    color(dc,surface(rgb));
    cairo_new_sub_path(dc);
    cairo_arc(dc,x+w-r,y+r,r,-G_PI_2,0);
    cairo_arc(dc,x+w-r,y+h-r,r,0,G_PI_2);
    cairo_arc(dc,x+r,y+h-r,r,G_PI_2,G_PI);
    cairo_arc(dc,x+r,y+r,r,G_PI,G_PI+G_PI_2);
    cairo_close_path(dc);cairo_fill(dc);
}
void tw_box(int x,int y,int w,int h,unsigned rgb){box(dc,x,y,w,h,surface(rgb),0);}
void tw_outline(int x,int y,int w,int h,unsigned rgb){box(dc,x,y,w,h,rgb,1);}
void tw_text(int x,int y,int w,int h,const U *s,unsigned rgb,int style){
    char *v=utf8(s);label(dc,x,y,w,h,v,style&32?rgb:surface(rgb),style);free(v);
}
static cairo_surface_t *pixels(const uint32_t *p,int w,int h){
    return cairo_image_surface_create_for_data((unsigned char*)p,CAIRO_FORMAT_RGB24,w,h,w*4);
}
void tw_image(const uint32_t *p,size_t n,int w,int h){
    if(n!=(size_t)w*h)return;
    cairo_surface_t *img=pixels(p,w,h);
    cairo_save(dc);cairo_set_source_surface(dc,img,22,136);cairo_paint(dc);cairo_restore(dc);
    cairo_surface_destroy(img);
}
int tw_png(const U *path,const uint32_t *p,size_t n,int w,int h){
    if(n!=(size_t)w*h)return 0;
    char *s=utf8(path);
    gchar *tmp=g_strconcat(s,".XXXXXX",NULL);
    int fd=g_mkstemp(tmp);
    cairo_surface_t *img=pixels(p,w,h);
    int ok=0;
    if(fd>=0){
        close(fd);
        ok=cairo_surface_write_to_png(img,tmp)==CAIRO_STATUS_SUCCESS && !rename(tmp,s);
        if(!ok)unlink(tmp);
    }
    cairo_surface_destroy(img);g_free(tmp);free(s);return ok;
}
void tw_tip(const U *name,const U *detail,const U *path,int system_file){
    char *a=utf8(name),*b=utf8(detail),*c=utf8(path);
    gchar *s=g_strjoin("\n",a,b,c,NULL);
    gchar *old=gtk_widget_get_tooltip_text(canvas);
    if(g_strcmp0(old,s))gtk_widget_set_tooltip_text(canvas,s);
    g_free(old);
    g_free(s);free(a);free(b);free(c);
}
void tw_hover(int x,int y,int w,int h,const U *s){
    if(!w || !h)gtk_widget_set_tooltip_text(canvas,NULL);
    tile_outline=(Hit){0,x,y,w,h};npath=0;
    free(status);status=utf8(s);gtk_widget_queue_draw(canvas);
}
void tw_size(int w,int h){
    if(w>=820 && w<=8192 && h>=560 && h<=8192)gtk_window_resize(GTK_WINDOW(window),w,h);
}
void tw_begin(int *w,int *h){
    width=MAX(800,gtk_widget_get_allocated_width(canvas));
    height=MAX(500,gtk_widget_get_allocated_height(canvas));
    gtk_widget_set_tooltip_text(canvas,NULL);
    start_frame(w,h);
    if(frame){cairo_destroy(dc);cairo_surface_destroy(frame);}
    frame=cairo_image_surface_create(CAIRO_FORMAT_RGB24,width,height);dc=cairo_create(frame);
}
void tw_present(void){gtk_widget_queue_draw(canvas);step();}
static gboolean key(GtkWidget *widget,GdkEventKey *e,gpointer data){
    if(trigger)gdk_event_free(trigger);
    trigger=gdk_event_copy((GdkEvent*)e);
    int k=e->keyval;
    int typing=gtk_widget_has_focus(search);
    ctrl=!!(e->state&GDK_CONTROL_MASK);
    if(k==GDK_KEY_Escape){
        if(busy)cancelled=1;
        else if(fullscreen)record_event(130);
        else if(typing){gtk_entry_set_text(GTK_ENTRY(search),"");gtk_widget_grab_focus(canvas);}
        else record_event(8);
        return TRUE;
    }
    if(busy){
        if(k==GDK_KEY_BackSpace || k==GDK_KEY_Home)record_event(k==GDK_KEY_Home?12:8);
        return TRUE;
    }
    int id=0;
    if(ctrl){
        if(k==GDK_KEY_f){gtk_widget_grab_focus(search);gtk_editable_select_region(GTK_EDITABLE(search),0,-1);return TRUE;}
        if(k==GDK_KEY_Tab)id=75;
        else if(!typing || k!=GDK_KEY_c)id=shortcut(k);
    }else if(e->state&GDK_MOD1_MASK)id=k==GDK_KEY_Left?101:k==GDK_KEY_Right?102:0;
    else if(k==GDK_KEY_F11)id=130;
    else if(k>=GDK_KEY_F3 && k<=GDK_KEY_F5)id=k==GDK_KEY_F3?16:k==GDK_KEY_F4?17:10;
    else if(k==GDK_KEY_Return && typing){gtk_widget_grab_focus(canvas);id=7;}
    else if(!typing){
        if(k==GDK_KEY_Tab || k==GDK_KEY_ISO_Left_Tab){
            int i=0;while(i<nhits && hits[i].id!=focus)i++;
            int index=(e->state&GDK_SHIFT_MASK)?i-1:(i==nhits?0:i+1);
            focus=index>=0 && index<nhits?hits[index].id:0;
            gtk_widget_queue_draw(canvas);return TRUE;
        }
        if(k==GDK_KEY_Return)id=focus?20000+focus:11;
        if(k==GDK_KEY_space)id=focus;
        if(k==GDK_KEY_BackSpace)id=8;
        if(k==GDK_KEY_Home)id=12;
        if(k==GDK_KEY_Page_Up)id=5;
        if(k==GDK_KEY_Page_Down)id=6;
    }
    if(id)record_event(id);
    return id!=0;
}
static gboolean button(GtkWidget *w,GdkEventButton *e,gpointer data){
    if(e->type!=GDK_BUTTON_RELEASE){
        if(trigger)gdk_event_free(trigger);
        trigger=gdk_event_copy((GdkEvent*)e);
        gtk_widget_grab_focus(canvas);focus=0;
        if(e->button==8 || e->button==9){record_event(e->button==8?101:102);return TRUE;}
    }
    pointer(e->x,e->y,e->type==GDK_BUTTON_RELEASE?0:e->button==3?3:e->type==GDK_2BUTTON_PRESS?11:2,!!(e->state&GDK_CONTROL_MASK));
    return TRUE;
}
static gboolean leave_canvas(GtkWidget *w,GdkEventCrossing *e,gpointer data){
    if(!busy){hover=0;record_event(73);}
    return FALSE;
}
static gboolean motion(GtkWidget *w,GdkEventMotion *e,gpointer data){
    pointer(e->x,e->y,4,!!(e->state&GDK_CONTROL_MASK));return TRUE;
}
static gboolean wheel(GtkWidget *w,GdkEventScroll *e,gpointer data){
    ctrl=!!(e->state&GDK_CONTROL_MASK);mx=e->x;my=e->y;
    record_event(e->direction==GDK_SCROLL_UP || e->delta_y<0?5:6);return TRUE;
}
static gboolean quit(GtkWidget *w,GdkEvent *e,gpointer data){record_event(0);return TRUE;}
static void resize(GtkWidget *w,GtkAllocation *a,gpointer data){
    if(a->width!=width || a->height!=height)record_event(1);
}
static gboolean changed(gpointer data){timer=0;record_event(7);return FALSE;}
static void query_changed(GtkEditable *w,gpointer data){
    if(timer)g_source_remove(timer);
    timer=g_timeout_add(220,changed,NULL);
}
static void drop(GtkWidget *w,GdkDragContext *ctx,gint x,gint y,GtkSelectionData *sel,guint info,guint time,gpointer data){
    gchar **uris=gtk_selection_data_get_uris(sel);
    gchar *p=uris && uris[0]?g_filename_from_uri(uris[0],NULL,NULL):NULL;
    if(p){free(dropped);dropped=strdup(p);record_event(70);}
    gtk_drag_finish(ctx,p!=NULL,FALSE,time);
    g_free(p);g_strfreev(uris);
}
int tw_init(void){
    if(!gtk_init_check(NULL,NULL))return 0;
    owner=pthread_self();
    window=gtk_window_new(GTK_WINDOW_TOPLEVEL);
    GInputStream *stream=g_memory_input_stream_new_from_data(icon_png,sizeof icon_png,NULL);
    GdkPixbuf *icon=gdk_pixbuf_new_from_stream(stream,NULL,NULL);
    g_object_unref(stream);
    if(icon){gtk_window_set_icon(GTK_WINDOW(window),icon);g_object_unref(icon);}
    gtk_window_set_title(GTK_WINDOW(window),"Tilewood");
    gtk_window_set_default_size(GTK_WINDOW(window),width,height);
    GtkWidget *overlay=gtk_overlay_new();
    gtk_container_add(GTK_CONTAINER(window),overlay);
    canvas=gtk_drawing_area_new();
    gtk_widget_set_size_request(canvas,800,500);
    gtk_widget_set_can_focus(canvas,TRUE);
    gtk_container_add(GTK_CONTAINER(overlay),canvas);
    search=gtk_search_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(search),"Ctrl+F");
    gtk_entry_set_max_length(GTK_ENTRY(search),127);
    gtk_widget_set_halign(search,GTK_ALIGN_END);gtk_widget_set_valign(search,GTK_ALIGN_START);
    gtk_widget_set_margin_top(search,10);gtk_widget_set_margin_end(search,22);
    gtk_entry_set_width_chars(GTK_ENTRY(search),13);
    gtk_widget_set_size_request(search,200,34);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay),search);
    gtk_widget_add_events(canvas,GDK_BUTTON_PRESS_MASK|GDK_BUTTON_RELEASE_MASK|GDK_POINTER_MOTION_MASK|GDK_LEAVE_NOTIFY_MASK|GDK_SCROLL_MASK);
#define CONNECT(w,s,f) g_signal_connect(w,s,G_CALLBACK(f),NULL)
    CONNECT(canvas,"draw",draw);CONNECT(canvas,"size-allocate",resize);
    CONNECT(canvas,"leave-notify-event",leave_canvas);
    CONNECT(canvas,"motion-notify-event",motion);CONNECT(canvas,"button-press-event",button);
    CONNECT(canvas,"button-release-event",button);CONNECT(canvas,"scroll-event",wheel);
    CONNECT(search,"changed",query_changed);CONNECT(window,"key-press-event",key);
    CONNECT(window,"delete-event",quit);
    gtk_drag_dest_set(window,GTK_DEST_DEFAULT_ALL,NULL,0,GDK_ACTION_COPY);
    gtk_drag_dest_add_uri_targets(window);CONNECT(window,"drag-data-received",drop);
    gtk_widget_show_all(window);gtk_widget_grab_focus(canvas);
    step();return 1;
}
int tw_poll(int *x,int *y){
    while(!event && !closed)gtk_main_iteration_do(TRUE);
    int e=event;event=0;*x=mx;*y=my;
    return closed?0:e;
}
int tw_query(U *out,size_t n){return output(gtk_entry_get_text(GTK_ENTRY(search)),out,n);}
void tw_clear(void){
    if(!search)return;
    gtk_entry_set_text(GTK_ENTRY(search),"");
    if(timer){g_source_remove(timer);timer=0;}
}
int tw_copy(const U *path){
    GtkClipboard *c=gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    char *p=utf8(path);gtk_clipboard_set_text(c,p,-1);gtk_clipboard_store(c);free(p);return 1;
}
int tw_data(U *out,size_t n){
    if(getenv("TILEWOOD_EPHEMERAL"))return 0;
    char exe[PATH_MAX];
    ssize_t k=readlink("/proc/self/exe",exe,sizeof exe-1);
    if(k<0)return 0;
    exe[k]=0;
    char *p=strrchr(exe,'/');
    if(!p || p-exe>PATH_MAX-20)return 0;
    strcpy(p,"/Tilewood.data");
    struct stat st;
    if(!lstat(exe,&st) && !S_ISDIR(st.st_mode))return 0;
    return output(exe,out,n);
}

static gboolean notify(gpointer data){
    char buf[8192] __attribute__((aligned(8)));
    ssize_t n=read(watch_fd,buf,sizeof buf);
    if(n>0)record_event(71);
    return TRUE;
}
// inotify is non-recursive. Watch only the selected root on this platform.
int tw_watch(const U *path){
    if(watch_source){g_source_remove(watch_source);watch_source=0;}
    if(watch_fd>=0){close(watch_fd);watch_fd=-1;}
    if(!*path)return 0;
    char *p=utf8(path);
    watch_fd=inotify_init1(IN_CLOEXEC|IN_NONBLOCK);
    int ok=watch_fd>=0 && inotify_add_watch(watch_fd,p,IN_CREATE|IN_DELETE|IN_MOVED_FROM|IN_MOVED_TO|IN_CLOSE_WRITE|IN_DELETE_SELF|IN_MOVE_SELF)>=0;
    free(p);
    if(!ok)return -1;
    watch_source=g_timeout_add(900,notify,NULL);
    return 1;
}
int tw_change(U *out,size_t n){return 0;}
static int choose(GtkFileChooserAction action,const char *ext,U *out,size_t cap){
    int save=action==GTK_FILE_CHOOSER_ACTION_SAVE;
    const char *verb=save ? (russian ? "Сохранить" : "Save") : (russian ? "Открыть" : "Open");
    GtkWidget *dialog=gtk_file_chooser_dialog_new(verb,GTK_WINDOW(window),action,
        (russian ? "Отмена" : "Cancel"),GTK_RESPONSE_CANCEL,verb,GTK_RESPONSE_ACCEPT,NULL);
    GtkFileChooser *fc=GTK_FILE_CHOOSER(dialog);
    if(ext){
        char pattern[40];snprintf(pattern,sizeof pattern,"*.%s",ext);
        GtkFileFilter *filter=gtk_file_filter_new();
        gtk_file_filter_add_pattern(filter,pattern);gtk_file_filter_set_name(filter,pattern);
        gtk_file_chooser_add_filter(fc,filter);
        if(save){
            snprintf(pattern,sizeof pattern,"Tilewood.%s",ext);
            gtk_file_chooser_set_current_name(fc,pattern);
            gtk_file_chooser_set_do_overwrite_confirmation(fc,TRUE);
        }
    }
    int n=0;
    if(gtk_dialog_run(GTK_DIALOG(dialog))==GTK_RESPONSE_ACCEPT){
        gchar *p=gtk_file_chooser_get_filename(fc);n=output(p,out,cap);g_free(p);
    }
    gtk_widget_destroy(dialog);return n;
}
int tw_pick(U *out,size_t n){return choose(GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,NULL,out,n);}
int tw_file(int save,const U *ext,U *out,size_t cap){
    char *s=utf8(ext);
    int n=choose(save?GTK_FILE_CHOOSER_ACTION_SAVE:GTK_FILE_CHOOSER_ACTION_OPEN,s,out,cap);
    free(s);return n;
}
static void info(const char *text){
    GtkWidget *d=gtk_message_dialog_new(GTK_WINDOW(window),GTK_DIALOG_MODAL,GTK_MESSAGE_INFO,GTK_BUTTONS_OK,"%s",text);
    gtk_dialog_run(GTK_DIALOG(d));gtk_widget_destroy(d);
}
void tw_info(const U *text){char *s=utf8(text);info(s);free(s);}
static int launch(const char *path){
    GFile *file=g_file_new_for_path(path);
    gchar *uri=g_file_get_uri(file);
    int ok=g_app_info_launch_default_for_uri(uri,NULL,NULL);
    g_free(uri);g_object_unref(file);return ok;
}
int tw_reveal(const U *text){
    char *s=utf8(text);gchar *parent=g_path_get_dirname(s);
    int ok=launch(parent);g_free(parent);free(s);return ok;
}
int tw_action(int action,const U *path,uint64_t modified,uint64_t bytes){
    char *s=utf8(path);int ok=0;
    if(action==1)ok=launch(s);
    if(action==2){
        struct stat st;
        if(!lstat(s,&st)){
            gchar *text=g_strdup_printf((russian ? "%s\n%lld Б\n%lld Б на диске" : "%s\n%lld B\n%lld B on disk"),s,(long long)st.st_size,(long long)st.st_blocks*512);
            info(text);g_free(text);ok=1;
        }
    }
    free(s);return ok?1:-1;
}
int tw_color(unsigned value){
    GtkWidget *d=gtk_color_chooser_dialog_new((russian ? "Цвет" : "Color"),GTK_WINDOW(window));
    GdkRGBA c={((value>>16)&255)/255.,((value>>8)&255)/255.,(value&255)/255.,1};
    gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(d),&c);
    int result=-1;
    if(gtk_dialog_run(GTK_DIALOG(d))==GTK_RESPONSE_OK){
        gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(d),&c);
        result=((int)(255*c.red+.5)<<16)|((int)(255*c.green+.5)<<8)|(int)(255*c.blue+.5);
    }
    gtk_widget_destroy(d);return result;
}
static int menu_id;
static void activate(GtkMenuItem *item,gpointer data){menu_id=GPOINTER_TO_INT(data);}
static void finish_menu(GtkWidget *m,gpointer data){gtk_main_quit();}
int tw_menu(const U *lines,int x,int y){
    GtkWidget *menu=gtk_menu_new();
    char *text=utf8(lines),*state=NULL;
    int n=0;menu_id=0;
    for(char *s=strtok_r(text,"\n",&state);s;s=strtok_r(NULL,"\n",&state)){
        GtkWidget *item;
        if(!strcmp(s,"-"))item=gtk_separator_menu_item_new();
        else {
            int check=s[0]=='+',off=s[0]=='!';
            item=check?gtk_check_menu_item_new_with_label(s+1):gtk_menu_item_new_with_label(s+off);
            if(check)gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(item),TRUE);
            gtk_widget_set_sensitive(item,!off);
            g_signal_connect(item,"activate",G_CALLBACK(activate),GINT_TO_POINTER(++n));
        }
        gtk_menu_shell_append(GTK_MENU_SHELL(menu),item);
    }
    free(text);
    gtk_widget_show_all(menu);
    CONNECT(menu,"selection-done",finish_menu);
    GdkRectangle r={x<0?mx:x,y<0?my:y,1,1};
    gtk_menu_popup_at_rect(GTK_MENU(menu),gtk_widget_get_window(canvas),&r,GDK_GRAVITY_SOUTH_WEST,GDK_GRAVITY_NORTH_WEST,trigger);
    gtk_main();gtk_widget_destroy(menu);return menu_id;
}
int tw_form(const U *heading,const U *spec,int mode,U *out,size_t cap){
    char *head=utf8(heading),*text=utf8(spec),*state=NULL;
    int viewer=mode==3;
    if(viewer)mode=1;
    GtkWidget *d=gtk_dialog_new_with_buttons(head,GTK_WINDOW(window),GTK_DIALOG_MODAL,
        viewer ? (russian ? "Закрыть" : "Close") : (russian ? "Отмена" : "Cancel"),GTK_RESPONSE_CANCEL,NULL);
    if(!viewer)gtk_dialog_add_button(GTK_DIALOG(d),russian ? "Применить" : "Apply",GTK_RESPONSE_OK);
    GtkWidget *grid=gtk_grid_new(),*inputs[16];
    gtk_grid_set_row_spacing(GTK_GRID(grid),6);gtk_grid_set_column_spacing(GTK_GRID(grid),14);
    gtk_container_set_border_width(GTK_CONTAINER(grid),14);
    gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(d))),grid);
    int count=0,combo[16]={0};
    for(char *s=mode?text:strtok_r(text,"\n",&state);s && count<16;s=mode?NULL:strtok_r(NULL,"\n",&state)){
        char *val=strchr(s,'\t');
        if(!val)break;
        *val++=0;
        char *options=strchr(s,'|');
        if(options)*options++=0;
        GtkWidget *lbl=gtk_label_new(s);
        gtk_widget_set_halign(lbl,GTK_ALIGN_START);
        gtk_grid_attach(GTK_GRID(grid),lbl,0,count,mode==1?2:1,1);
        GtkWidget *field,*wrap=NULL;
        if(mode==1){
            field=gtk_text_view_new();
            if(viewer){
                gtk_text_view_set_editable(GTK_TEXT_VIEW(field),FALSE);
                gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(field),GTK_WRAP_WORD_CHAR);
            }
            gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(field)),val,-1);
            wrap=gtk_scrolled_window_new(NULL,NULL);gtk_container_add(GTK_CONTAINER(wrap),field);
            gtk_widget_set_size_request(wrap,550,320);
        }else if(options || mode==2){
            field=mode==2?gtk_combo_box_text_new_with_entry():gtk_combo_box_text_new();
            char *ctx=NULL;
            if(options)for(char *p=strtok_r(options,"|",&ctx);p;p=strtok_r(NULL,"|",&ctx))
                gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(field),p);
            if(mode==2)gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(field))),val);
            else {combo[count]=1;gtk_combo_box_set_active(GTK_COMBO_BOX(field),atoi(val));}
        }else{
            field=gtk_entry_new();gtk_entry_set_text(GTK_ENTRY(field),val);
        }
        if(mode!=1)gtk_widget_set_size_request(field,310,-1);
        gtk_grid_attach(GTK_GRID(grid),wrap?wrap:field,mode==1?0:1,mode==1?1:count,mode==1?2:1,1);
        inputs[count++]=field;
    }
    gtk_widget_show_all(d);
    int result=-1;
    if(gtk_dialog_run(GTK_DIALOG(d))==GTK_RESPONSE_OK){
        GString *value=g_string_new("");
        for(int i=0;i<count;i++){
            if(i)g_string_append_c(value,'\n');
            if(mode==1){
                GtkTextBuffer *b=gtk_text_view_get_buffer(GTK_TEXT_VIEW(inputs[i]));
                GtkTextIter a,z;gtk_text_buffer_get_bounds(b,&a,&z);
                gchar *t=gtk_text_buffer_get_text(b,&a,&z,FALSE);
                g_string_append(value,t);g_free(t);
            }else if(combo[i])g_string_append_printf(value,"%d",gtk_combo_box_get_active(GTK_COMBO_BOX(inputs[i])));
            else g_string_append(value,gtk_entry_get_text(GTK_ENTRY(mode==2?gtk_bin_get_child(GTK_BIN(inputs[i])):inputs[i])));
        }
        result=output(value->str,out,cap);g_string_free(value,TRUE);
    }
    gtk_widget_destroy(d);free(text);free(head);return result;
}
static void page(GtkPrintOperation *op,GtkPrintContext *ctx,int index,gpointer data){
    cairo_t *c=gtk_print_context_get_cairo_context(ctx);
    double ratio=MIN(gtk_print_context_get_width(ctx)/(splitter-30),gtk_print_context_get_height(ctx)/(height-234));
    cairo_scale(c,ratio,ratio);
    cairo_rectangle(c,0,0,splitter-30,height-234);cairo_clip(c);
    cairo_set_source_surface(c,frame,-22,-136);cairo_paint(c);
}
int tw_print(void){
    GtkPrintOperation *op=gtk_print_operation_new();
    gtk_print_operation_set_n_pages(op,1);CONNECT(op,"draw-page",page);
    int result=gtk_print_operation_run(op,GTK_PRINT_OPERATION_ACTION_PRINT_DIALOG,GTK_WINDOW(window),NULL);
    g_object_unref(op);return result==GTK_PRINT_OPERATION_RESULT_ERROR?-1:1;
}
