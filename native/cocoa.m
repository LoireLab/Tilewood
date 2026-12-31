#import <Cocoa/Cocoa.h>
#import <CoreServices/CoreServices.h>
#include "posix.h"

@interface TWCanvas : NSView <NSWindowDelegate,NSMenuDelegate,NSSearchFieldDelegate>
@end
static NSWindow *window;
static TWCanvas *canvas;
static NSSearchField *search;
static NSBitmapImageRep *back;
static NSGraphicsContext *context;
static int menuAnswer, russian;
int tw_fullscreen(int on){
    if(!!(window.styleMask&NSWindowStyleMaskFullScreen)!=on)[window toggleFullScreen:nil];
    return on;
}
static NSString *string16(const U *s){
    size_t n=0;while(s[n])n++;
    return [[NSString alloc] initWithCharacters:s length:n] ?: @"";
}
static char *utf8(const U *s){
    @autoreleasepool {return strdup(string16(s).UTF8String ?: "");}
}
static int copyString(NSString *s,U *out,size_t cap){
    if(!s || s.length>=cap)return 0;
    [s getCharacters:out range:NSMakeRange(0,s.length)];return (int)s.length;
}
static int output(const char *s,U *out,size_t cap){
    @autoreleasepool {return copyString([NSString stringWithUTF8String:s],out,cap);}
}
int tw_drives(U *out,size_t cap){
    @autoreleasepool {
        size_t n=add_mount(out,cap,0,"/");
        NSArray *volumes=[[NSFileManager defaultManager] mountedVolumeURLsIncludingResourceValuesForKeys:nil
            options:NSVolumeEnumerationSkipHiddenVolumes];
        for(NSURL *url in volumes){
            NSString *path=url.path;
            if(path && ![path isEqualToString:@"/"]) n=add_mount(out,cap,n,path.UTF8String);
        }
        return (int)n;
    }
}
static void nextEvent(NSDate *limit){
    @autoreleasepool {
        NSEvent *e=[NSApp nextEventMatchingMask:NSEventMaskAny untilDate:limit inMode:NSDefaultRunLoopMode dequeue:YES];
        if(e)[NSApp sendEvent:e];
        [NSApp updateWindows];
    }
}
static void step(void){nextEvent([NSDate distantPast]);}
static void title(uint64_t files,uint64_t bytes){
    @autoreleasepool {
        window.title=busy==1?[NSString stringWithFormat:(russian ? @"Tilewood     %llu файлов    %llu МиБ    Esc" : @"Tilewood     Files: %llu    %llu MiB    Esc"),files,bytes]:@"Tilewood";
        if(progress_total)window.title=[NSString stringWithFormat:@"Tilewood      %d%%      Esc",read_bar(1,0,processed,progress_total).percent];
        search.enabled=!busy;
        [canvas setNeedsDisplayInRect:NSMakeRect(0,height-39,width,39)];
    }
}
static NSColor *color(unsigned rgb){
    return [NSColor colorWithSRGBRed:((rgb>>16)&255)/255. green:((rgb>>8)&255)/255. blue:(rgb&255)/255. alpha:1];
}
void tw_scope(const U *s){
    @autoreleasepool {search.placeholderString=string16(s);}
}
void tw_stroke(int x,int y,const int *p,size_t n,unsigned rgb){
    @autoreleasepool {
        NSBezierPath *line=[NSBezierPath bezierPath];
        line.lineWidth=1.35;
        BOOL move=YES;
        for(size_t i=0;i+1<n;i+=2){
            if(p[i]<0){move=YES;continue;}
            NSPoint point=NSMakePoint(x+p[i],y+p[i+1]);
            if(move)[line moveToPoint:point];else [line lineToPoint:point];
            move=NO;
        }
        [color(surface(rgb)) setStroke];[line stroke];
    }
}
static NSFont *label_font(int style){
    int sizes[]={14,15,22,12};
    return [NSFont systemFontOfSize:sizes[style&3] weight:(style&3)?NSFontWeightSemibold:NSFontWeightRegular];
}
int tw_measure(const U *s,int style){
    @autoreleasepool {return (int)ceil([string16(s) sizeWithAttributes:@{NSFontAttributeName:label_font(style)}].width);}
}
static void label(int x,int y,int w,int h,NSString *s,unsigned rgb,int style){
    if(w<=0 || h<=0 || !s)return;
    NSFont *font=label_font(style);
    NSMutableParagraphStyle *p=[[NSMutableParagraphStyle alloc]init];
    p.lineBreakMode=(style&16)?NSLineBreakByTruncatingMiddle:NSLineBreakByTruncatingTail;
    p.alignment=(style&8)?NSTextAlignmentCenter:(style&4)?NSTextAlignmentRight:NSTextAlignmentLeft;
    NSDictionary *attrs=@{NSFontAttributeName:font, NSForegroundColorAttributeName:color(rgb),NSParagraphStyleAttributeName:p};
    CGFloat line=ceil(font.ascender-font.descender+font.leading);
    [s drawWithRect:NSMakeRect(x,y+(h-line)*.5,w,line) options:NSStringDrawingTruncatesLastVisibleLine attributes:attrs];
}
static void ring(Hit r,unsigned rgb){
    if(r.w<1||r.h<1)return;
    [color(rgb) set]; NSFrameRectWithWidth(NSMakeRect(r.x,r.y,r.w,r.h),2);
}
static void mouse(NSEvent *e,int kind){
    NSPoint p=[canvas convertPoint:e.locationInWindow fromView:nil];
    pointer(p.x,p.y,kind,!!(e.modifierFlags&(NSEventModifierFlagControl|NSEventModifierFlagCommand)));
    [canvas setNeedsDisplay:YES];
}
static BOOL keyboard(NSEvent *e){
    NSString *str=e.charactersIgnoringModifiers;
    if(!str.length)return NO;
    unichar k=[str characterAtIndex:0];
    ctrl=!!(e.modifierFlags&NSEventModifierFlagCommand);
    if(k==27){
        if(busy)cancelled=1;
        else if(window.styleMask&NSWindowStyleMaskFullScreen)record_event(130);
        else record_event(8);
        return YES;
    }
    if(busy){
        if(k==NSDeleteCharacter || k==NSHomeFunctionKey)record_event(k==NSHomeFunctionKey?12:8);
        return YES;
    }
    if(ctrl && k=='f'){[window makeFirstResponder:search];return YES;}
    if(ctrl && k=='q'){record_event(0);return YES;}
    if(ctrl && (k=='['||k==']')){record_event(k=='['?101:102);return YES;}
    if(ctrl && shortcut(k)){record_event(shortcut(k));return YES;}
    if(k==NSTabCharacter || k==NSBackTabCharacter){
        int i=0;while(i<nhits && hits[i].id!=focus)i++;
        int index=k==NSBackTabCharacter?i-1:i==nhits?0:i+1;
        focus=index>=0 && index<nhits?hits[index].id:0;
        [canvas setNeedsDisplay:YES];return YES;
    }
    int action=0;
    switch(k){
        case NSDeleteCharacter:case NSBackspaceCharacter:action=8;break;
        case NSCarriageReturnCharacter:action=focus?20000+focus:11;break;
        case ' ':action=focus;break;
        case NSHomeFunctionKey:action=12;break;
        case NSPageDownFunctionKey:action=6;break;
        case NSPageUpFunctionKey:action=5;break;
        case NSF3FunctionKey:action=16;break;
        case NSF4FunctionKey:action=17;break;
        case NSF5FunctionKey:action=10;break;
        case NSF11FunctionKey:action=130;break;
    }
    if(action)record_event(action);
    return action!=0;
}
@implementation TWCanvas
-(BOOL)isFlipped{return YES;}
-(BOOL)acceptsFirstResponder{return YES;}
-(BOOL)windowShouldClose:(id)sender{record_event(0);return NO;}
-(void)windowDidResize:(NSNotification*)n{record_event(1);}
-(void)mouseExited:(NSEvent*)e{if(!busy){hover=0;record_event(73);}}
-(void)mouseMoved:(NSEvent*)e{mouse(e,4);}
-(void)mouseDown:(NSEvent*)e{
    [window makeFirstResponder:self];focus=0;
    mouse(e,e.clickCount==2?11:2);
}
-(void)mouseUp:(NSEvent*)e{mouse(e,0);}
-(void)rightMouseDown:(NSEvent*)e{mouse(e,3);}
-(void)otherMouseDown:(NSEvent*)e{if(e.buttonNumber>=3)record_event(e.buttonNumber==3?101:102);}
-(void)scrollWheel:(NSEvent*)e{
    NSPoint p=[self convertPoint:e.locationInWindow fromView:nil];mx=p.x;my=p.y;
    ctrl=!!(e.modifierFlags&(NSEventModifierFlagControl|NSEventModifierFlagCommand));
    if(e.scrollingDeltaY)record_event(e.scrollingDeltaY>0?5:6);
}
-(void)keyDown:(NSEvent*)e{if(!keyboard(e))[super keyDown:e];}
-(BOOL)performKeyEquivalent:(NSEvent*)e{
    if(window.firstResponder==self && (e.modifierFlags&NSEventModifierFlagCommand) && keyboard(e))return YES;
    return [super performKeyEquivalent:e];
}
-(void)controlTextDidChange:(NSNotification*)note{record_event(7);}
-(void)controlTextDidEndEditing:(NSNotification*)note{[window makeFirstResponder:self];record_event(7);}
-(void)pickItem:(NSMenuItem*)item{menuAnswer=(int)item.tag;}
-(NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender{return NSDragOperationCopy;}
-(BOOL)performDragOperation:(id<NSDraggingInfo>)sender{
    NSArray *urls=[sender.draggingPasteboard readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey:@YES}];
    NSURL *url=urls.firstObject;
    if(!url.isFileURL)return NO;
    free(dropped);dropped=strdup(url.path.UTF8String);record_event(70);return YES;
}
-(void)drawRect:(NSRect)dirty{
    [back drawInRect:self.bounds fromRect:NSZeroRect operation:NSCompositingOperationCopy fraction:1 respectFlipped:YES hints:nil];
    for(int i=0;i<nhits;i++)if(selected(hits[i].id))ring(hits[i],surface(0x8be9d4));
    for(int i=0;i<npath;i++)ring(ancestors[i],dir_color);
    ring(tile_outline,file_color);
    if(busy || (status && *status)){[color(surface(0x151f2f)) setFill];NSRectFill(NSMakeRect(0,height-39,width-(busy?0:status_inset),39));}
    if(status)label(22,height-38,width-44-(busy?210:status_inset),38,[NSString stringWithUTF8String:status],surface(0xe9f5ff),16);
    if(busy){
        ReadBar r=read_bar(width-44,tw_now()/10000,processed,progress_total);
        [color(surface(0x26354a)) setFill];NSRectFill(NSMakeRect(22,height-39,width-44,5));
        [color(surface(0x63e1c4)) setFill];NSRectFill(NSMakeRect(22+r.x,height-39,r.span,5));
        NSString *text=r.percent>=0?[NSString stringWithFormat:@"%d%%",r.percent]:
            busy!=1?@"":[NSString stringWithFormat:russian?@"Файлов  %llu":@"Files  %llu",(unsigned long long)processed];
        label(width-232,height-36,210,34,text,surface(0x8be9d4),5);
    }
}
@end

int tw_language(int mode){
    @autoreleasepool {
        NSString *lang = NSLocale.preferredLanguages.firstObject;
        russian = mode == 2 || (mode == 0 && ([lang isEqualToString:@"ru"] || [lang hasPrefix:@"ru-"]));
        NSMenu *menu=[[NSMenu alloc]initWithTitle:@"Tilewood"];
        NSMenuItem *app=[menu addItemWithTitle:@"Tilewood" action:nil keyEquivalent:@""];
        app.submenu=[[NSMenu alloc]initWithTitle:@"Tilewood"];
        [app.submenu addItemWithTitle:(russian ? @"Завершить Tilewood" : @"Quit Tilewood") action:@selector(performClose:) keyEquivalent:@"q"];
        NSMenuItem *edit=[menu addItemWithTitle:(russian ? @"Правка" : @"Edit") action:nil keyEquivalent:@""];
        edit.submenu=[[NSMenu alloc]initWithTitle:(russian ? @"Правка" : @"Edit")];
        [edit.submenu addItemWithTitle:(russian ? @"Копировать" : @"Copy") action:@selector(copy:) keyEquivalent:@"c"];
        [edit.submenu addItemWithTitle:(russian ? @"Вставить" : @"Paste") action:@selector(paste:) keyEquivalent:@"v"];
        [edit.submenu addItemWithTitle:(russian ? @"Выбрать всё" : @"Select All") action:@selector(selectAll:) keyEquivalent:@"a"];
        NSApp.mainMenu=menu;
        return russian;
    }
}
int tw_init(void){
    @autoreleasepool {
        if(!pthread_main_np())return 0;
        owner=pthread_self();
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        [NSApp finishLaunching];
        NSRect rect=NSMakeRect(0,0,width,height);
        window=[[NSWindow alloc]initWithContentRect:rect styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
        window.title=@"Tilewood";window.contentMinSize=NSMakeSize(800,500);
        canvas=[[TWCanvas alloc]initWithFrame:rect];window.contentView=canvas;window.delegate=canvas;
        [canvas addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
            options:NSTrackingMouseEnteredAndExited|NSTrackingActiveInKeyWindow|NSTrackingInVisibleRect
            owner:canvas userInfo:nil]];
        window.acceptsMouseMovedEvents=YES;
        [canvas registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
        search=[[NSSearchField alloc]initWithFrame:NSMakeRect(width-222,12,200,30)];
        search.delegate=canvas;search.placeholderString=@"⌘F";
        search.autoresizingMask=NSViewMinXMargin|NSViewMaxYMargin;
        [canvas addSubview:search];[window makeFirstResponder:canvas];
        [window center];[window makeKeyAndOrderFront:nil];[NSApp activateIgnoringOtherApps:YES];
        return 1;
    }
}
int tw_poll(int *x,int *y){
    @autoreleasepool {
        while(!closed && !event)nextEvent([NSDate dateWithTimeIntervalSinceNow:.1]);
        *x=mx;*y=my;int result=event;event=0;return closed?0:result;
    }
}
void tw_size(int w,int h){
    if(w>=800 && w<=8192 && h>=500 && h<=8192)[window setContentSize:NSMakeSize(w,h)];
}
void tw_theme(int theme,int split){
    splitter=split;
    light=theme==2 || (!theme && [[window.effectiveAppearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua,NSAppearanceNameDarkAqua]] isEqual:NSAppearanceNameAqua]);
}
void tw_begin(int *w,int *h){
    @autoreleasepool {
        width=MAX(800,(int)canvas.bounds.size.width);height=MAX(500,(int)canvas.bounds.size.height);
        canvas.toolTip=nil;start_frame(w,h);
        back=[[NSBitmapImageRep alloc]initWithBitmapDataPlanes:NULL pixelsWide:width pixelsHigh:height bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:width*4 bitsPerPixel:32];
        context=[NSGraphicsContext graphicsContextWithBitmapImageRep:back];
        CGContextRef c=context.CGContext;
        CGContextTranslateCTM(c,0,height);CGContextScaleCTM(c,1,-1);
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithCGContext:c flipped:YES];
    }
}
void tw_present(void){
    [NSGraphicsContext restoreGraphicsState];context=nil;
    [canvas setNeedsDisplay:YES];[canvas displayIfNeeded];
}
void tw_logo(int x,int y,int size){
    @autoreleasepool {
        [NSApp.applicationIconImage drawInRect:NSMakeRect(x,y,size,size) fromRect:NSZeroRect
            operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
    }
}
void tw_panel(int x,int y,int w,int h,int r,unsigned c){
    @autoreleasepool {
        [color(surface(c)) setFill];
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x,y,w,h) xRadius:r yRadius:r] fill];
    }
}
void tw_box(int x,int y,int w,int h,unsigned c){
    @autoreleasepool {[color(surface(c)) setFill];NSRectFill(NSMakeRect(x,y,w,h));}
}
void tw_text(int x,int y,int w,int h,const U *s,unsigned rgb,int style){
    @autoreleasepool {label(x,y,w,h,string16(s),style&32?rgb:surface(rgb),style);}
}
void tw_outline(int x,int y,int w,int h,unsigned rgb){@autoreleasepool {ring((Hit){0,x,y,w,h},rgb);}}
void tw_tip(const U *name,const U *detail,const U *path,int system_file){
    @autoreleasepool {
        NSString *text=[NSString stringWithFormat:@"%@\n%@\n%@",string16(name),string16(detail),string16(path)];
        if(![canvas.toolTip isEqualToString:text])canvas.toolTip=text;
    }
}
void tw_hover(int x,int y,int w,int h,const U *s){
    if(!w || !h)canvas.toolTip=nil;
    free(status);status=utf8(s);tile_outline=(Hit){0,x,y,w,h};npath=0;[canvas setNeedsDisplay:YES];
}
static NSBitmapImageRep *bitmap(const uint32_t *p,int w,int h){
    NSBitmapImageRep *img=[[NSBitmapImageRep alloc]initWithBitmapDataPlanes:NULL pixelsWide:w pixelsHigh:h bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:w*4 bitsPerPixel:32];
    unsigned char *dst=img.bitmapData;
    for(size_t i=0;i<(size_t)w*h;i++){
        *dst++=p[i]>>16;*dst++=p[i]>>8;*dst++=p[i];*dst++=255;
    }
    return img;
}
void tw_image(const uint32_t *p,size_t n,int w,int h){
    if(n!=(size_t)w*h)return;
    @autoreleasepool {
        [bitmap(p,w,h) drawInRect:NSMakeRect(22,136,w,h) fromRect:NSZeroRect operation:NSCompositingOperationCopy fraction:1 respectFlipped:YES hints:nil];
    }
}
int tw_png(const U *path,const uint32_t *p,size_t n,int w,int h){
    @autoreleasepool {
        if(n!=(size_t)w*h)return 0;
        NSData *data=[bitmap(p,w,h) representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        return [data writeToFile:string16(path) atomically:YES];
    }
}

int tw_query(U *out,size_t n){return copyString(search.stringValue,out,n);}
void tw_clear(void){search.stringValue=@"";}
int tw_data(U *out,size_t n){
    @autoreleasepool {
        if(getenv("TILEWOOD_EPHEMERAL"))return 0;
        // Writing into an app bundle would invalidate its code signature.
        NSString *dir=[NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/Tilewood"];
        struct stat st;
        if(!lstat(dir.fileSystemRepresentation,&st) && !S_ISDIR(st.st_mode))return 0;
        return copyString(dir,out,n);
    }
}
int tw_copy(const U *text){
    @autoreleasepool {
        NSPasteboard *pb=NSPasteboard.generalPasteboard;[pb clearContents];
        return [pb setString:string16(text) forType:NSPasteboardTypeString];
    }
}
void tw_info(const U *text){
    @autoreleasepool {
        NSAlert *d=[NSAlert new];d.messageText=@"Tilewood";d.informativeText=string16(text);[d runModal];
    }
}
int tw_menu(const U *lines,int x,int y){
    @autoreleasepool {
        NSMenu *menu=[[NSMenu alloc]initWithTitle:@"Tilewood"];menu.autoenablesItems=NO;
        int index=0;menuAnswer=0;
        for(NSString *line in [string16(lines) componentsSeparatedByString:@"\n"]){
            if(!line.length)continue;
            if([line isEqual:@"-"]){[menu addItem:NSMenuItem.separatorItem];continue;}
            BOOL check=[line hasPrefix:@"+"],off=[line hasPrefix:@"!"];
            NSString *title=[line substringFromIndex:(check||off)?1:0];
            NSMenuItem *item=[menu addItemWithTitle:title action:@selector(pickItem:) keyEquivalent:@""];
            item.tag=++index;item.target=canvas;item.enabled=!off;
            if(check)item.state=NSControlStateValueOn;
        }
        [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(x<0?mx:x,y<0?my:y) inView:canvas];
        return menuAnswer;
    }
}
int tw_pick(U *out,size_t n){
    @autoreleasepool {
        NSOpenPanel *p=NSOpenPanel.openPanel;p.canChooseFiles=NO;p.canChooseDirectories=YES;
        return [p runModal]==NSModalResponseOK?copyString(p.URL.path,out,n):0;
    }
}
int tw_file(int save,const U *ext,U *out,size_t n){
    @autoreleasepool {
        NSSavePanel *p=save?NSSavePanel.savePanel:NSOpenPanel.openPanel;
        p.allowedFileTypes=@[string16(ext)];
        if(save)p.nameFieldStringValue=[@"Tilewood." stringByAppendingString:string16(ext)];
        return [p runModal]==NSModalResponseOK?copyString(p.URL.path,out,n):0;
    }
}
int tw_reveal(const U *path){
    @autoreleasepool {
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:string16(path)]]];return 1;
    }
}
int tw_action(int action,const U *path,uint64_t modified,uint64_t bytes){
    @autoreleasepool {
        NSString *p=string16(path);
        if(action==1)return [NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:p]]?1:-1;
        if(action==2){
            struct stat st;if(lstat(p.fileSystemRepresentation,&st))return -1;
            NSAlert *d=[NSAlert new];d.messageText=p;
            d.informativeText=[NSString stringWithFormat:(russian ? @"%lld Б\n%lld Б на диске" : @"%lld B\n%lld B on disk"),st.st_size,st.st_blocks*512];
            [d runModal];return 1;
        }
        return -1;
    }
}
int tw_form(const U *heading,const U *spec,int mode,U *out,size_t cap){
    @autoreleasepool {
        NSAlert *dialog=[NSAlert new];dialog.messageText=string16(heading);
        BOOL viewer=mode==3;
        if(viewer){
            mode=1;
            [dialog addButtonWithTitle:(russian ? @"Закрыть" : @"Close")];
        }else{
            [dialog addButtonWithTitle:(russian ? @"Применить" : @"Apply")];[dialog addButtonWithTitle:(russian ? @"Отмена" : @"Cancel")];
        }
        NSString *text=string16(spec);
        NSArray *lines=mode?@[text]:[text componentsSeparatedByString:@"\n"];
        CGFloat h=mode==1?310:lines.count*34;
        NSView *view=[[NSView alloc]initWithFrame:NSMakeRect(0,0,520,h)];
        NSMutableArray *fields=[NSMutableArray array];
        for(NSString *line in lines){
            NSRange tab=[line rangeOfString:@"\t"];
            if(tab.location==NSNotFound)return -1;
            NSArray *labels=[[line substringToIndex:tab.location] componentsSeparatedByString:@"|"];
            NSString *value=[line substringFromIndex:tab.location+1];
            CGFloat y=h-(fields.count+1)*34;
            NSTextField *lbl=[NSTextField labelWithString:labels.firstObject];
            lbl.frame=NSMakeRect(0,y,mode==1?520:220,26);[view addSubview:lbl];
            NSRect r=NSMakeRect(220,y,300,27);
            if(mode==1){
                NSScrollView *scroll=[[NSScrollView alloc]initWithFrame:NSMakeRect(0,0,520,270)];
                NSTextView *f=[[NSTextView alloc]initWithFrame:scroll.bounds];
                f.richText=NO;f.editable=!viewer;f.string=value;scroll.documentView=f;scroll.hasVerticalScroller=YES;
                [view addSubview:scroll];[fields addObject:f];
            }else if(mode==2){
                NSComboBox *f=[[NSComboBox alloc]initWithFrame:r];
                for(int i=1;i<labels.count;i++)[f addItemWithObjectValue:labels[i]];
                f.stringValue=value;[view addSubview:f];[fields addObject:f];
            }else if(labels.count>1){
                NSPopUpButton *f=[[NSPopUpButton alloc]initWithFrame:r pullsDown:NO];
                for(int i=1;i<labels.count;i++)[f addItemWithTitle:labels[i]];
                [f selectItemAtIndex:value.integerValue];[view addSubview:f];[fields addObject:f];
            }else{
                NSTextField *f=[[NSTextField alloc]initWithFrame:r];f.stringValue=value;
                [view addSubview:f];[fields addObject:f];
            }
        }
        dialog.accessoryView=view;
        if([dialog runModal]!=NSAlertFirstButtonReturn || viewer)return -1;
        NSMutableArray *values=[NSMutableArray array];
        for(id f in fields){
            if([f isKindOfClass:NSPopUpButton.class])[values addObject:@([f indexOfSelectedItem]).stringValue];
            else if(mode==1)[values addObject:[f string]];
            else [values addObject:[f stringValue]];
        }
        return copyString([values componentsJoinedByString:@"\n"],out,cap);
    }
}
int tw_color(unsigned rgb){
    @autoreleasepool {
        NSColorWell *well=[[NSColorWell alloc]initWithFrame:NSMakeRect(0,0,160,40)];
        well.color=color(rgb);
        NSAlert *d=[NSAlert new];d.messageText=(russian ? @"Выберите цвет" : @"Choose a color");d.accessoryView=well;
        [d addButtonWithTitle:(russian ? @"Применить" : @"Apply")];[d addButtonWithTitle:(russian ? @"Отмена" : @"Cancel")];
        NSInteger answer=[d runModal];[well deactivate];
        if(answer!=NSAlertFirstButtonReturn)return -1;
        NSColor *c=[well.color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
        return ((int)round(c.redComponent*255)<<16)|((int)round(c.greenComponent*255)<<8)|(int)round(c.blueComponent*255);
    }
}
int tw_print(void){
    @autoreleasepool {
        NSImage *image=[[NSImage alloc]initWithSize:back.size];[image addRepresentation:back];
        NSImageView *v=[[NSImageView alloc]initWithFrame:NSMakeRect(0,0,width,height)];v.image=image;
        NSPrintInfo *info=[NSPrintInfo.sharedPrintInfo copy];
        info.horizontalPagination=NSFitPagination;info.verticalPagination=NSFitPagination;
        return [[NSPrintOperation printOperationWithView:v printInfo:info] runOperation]?1:0;
    }
}
static FSEventStreamRef stream;
static void changed(ConstFSEventStreamRef ref,void *ctx,size_t n,void *paths,const FSEventStreamEventFlags flags[],const FSEventStreamEventId ids[]){
    record_event(71);
}
int tw_watch(const U *path){
    @autoreleasepool {
        if(stream){FSEventStreamStop(stream);FSEventStreamInvalidate(stream);FSEventStreamRelease(stream);stream=NULL;}
        if(!*path)return 0;
        NSString *dir=[string16(path) stringByStandardizingPath];
        if(![dir isAbsolutePath])dir=[NSFileManager.defaultManager.currentDirectoryPath stringByAppendingPathComponent:dir];
        stream=FSEventStreamCreate(NULL,changed,NULL,(__bridge CFArrayRef)@[dir],kFSEventStreamEventIdSinceNow,1.0,kFSEventStreamCreateFlagNone);
        if(!stream)return -1;
        FSEventStreamSetDispatchQueue(stream,dispatch_get_main_queue());
        return FSEventStreamStart(stream)?1:-1;
    }
}
int tw_change(U *out,size_t cap){return -1;}
