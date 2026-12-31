// The number of files on an unexplored volume is unknown. Animate until
// a later pass has an exact denominator, then show actual work completed.
typedef struct { int x, span, percent; } ReadBar;
static ReadBar read_bar(int width,uint64_t now_ms,uint64_t done,uint64_t total) {
    if(total){
        double fraction=done>=total?1.0:(double)done/total;
        return (ReadBar){0,(int)(width*fraction),(int)(fraction*100)};
    }
    int step=(int)(now_ms%2400);
    if(step>1200)step=2400-step;
    return (ReadBar){step*(width-width/4)/1200,width/4,-1};
}
static int preview_id,preview_x,preview_y;
static void preview_action(int id,int x,int y){
    if(id==1 || id==2 || id==8 || id==12 || id==103 ||
       (id>=200 && id<300) || (id>=1000 && id<3000)){
        if(!preview_id || preview_id==1){
            preview_id=id;preview_x=x;preview_y=y;
        }
    }
}
int tw_preview(int *x,int *y){
    int id=preview_id;
    preview_id=0;*x=preview_x;*y=preview_y;
    return id;
}
