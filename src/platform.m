// FableCraft platform layer: Cocoa window + OpenGL 4.1 core context + input,
// plus an offscreen CGL path for --screenshot and a headless --selftest path.
#import <Cocoa/Cocoa.h>
#import <OpenGL/gl3.h>
#import <OpenGL/OpenGL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "util.h"

static Input g_in;
static bool g_captured = false;
static bool g_quit = false;
static float g_scale = 1.0f;
static double g_smoke_deadline = 0;
static const char *g_save_root = "saves";

void platform_request_quit(void) { g_quit = true; }
bool platform_mouse_captured(void) { return g_captured; }

void platform_set_mouse_captured(bool c) {
    if (c == g_captured) return;
    g_captured = c;
    if (c) {
        CGAssociateMouseAndMouseCursorPosition(false);
        [NSCursor hide];
    } else {
        CGAssociateMouseAndMouseCursorPosition(true);
        [NSCursor unhide];
    }
}

static void input_end_frame(Input *in) {
    memset(in->pressed, 0, sizeof in->pressed);
    memset(in->mpressed, 0, sizeof in->mpressed);
    memset(in->mreleased, 0, sizeof in->mreleased);
    in->mouse_dx = in->mouse_dy = 0;
    in->wheel = 0;
    in->focus_lost = false;
}

// ---------------------------------------------------------------- GameView

@interface GameView : NSOpenGLView {
    double last_t;
    bool inited;
    bool in_frame;
}
- (void)tick;
@end

@implementation GameView

- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)isOpaque { return YES; }

- (void)prepareOpenGL {
    [super prepareOpenGL];
    GLint vsync = 1;
    [[self openGLContext] setValues:&vsync forParameter:NSOpenGLContextParameterSwapInterval];
}

- (void)ensureInit {
    if (inited) return;
    inited = true;
    NSRect b = [self convertRectToBacking:self.bounds];
    g_scale = (float)(b.size.width / self.bounds.size.width);
    game_init((int)b.size.width, (int)b.size.height, g_scale, g_save_root);
    last_t = time_now();
}

- (void)reshape {
    [super reshape];
    [[self openGLContext] makeCurrentContext];
    if (!inited) return;
    NSRect b = [self convertRectToBacking:self.bounds];
    g_scale = (float)(b.size.width / self.bounds.size.width);
    game_resize((int)b.size.width, (int)b.size.height, g_scale);
}

- (void)tick {
    if (in_frame) return;
    in_frame = true;
    if (g_quit || (g_smoke_deadline > 0 && time_now() > g_smoke_deadline)) {
        in_frame = false;
        [NSApp terminate:nil];
        return;
    }
    [[self openGLContext] makeCurrentContext];
    [self ensureInit];
    double t = time_now();
    float dt = (float)(t - last_t);
    last_t = t;
    if (dt > 0.1f) dt = 0.1f;
    bool cont = game_frame(&g_in, dt);
    input_end_frame(&g_in);
    [[self openGLContext] flushBuffer];
    in_frame = false;
    if (!cont) [NSApp terminate:nil];
}

- (void)drawRect:(NSRect)r { [self tick]; }

// ------------------------------ input

- (void)keyDown:(NSEvent *)e {
    unsigned short kc = e.keyCode;
    if (kc < KC_COUNT) {
        if (!g_in.keys[kc] || ![e isARepeat]) {
            if (![e isARepeat]) g_in.pressed[kc] = true;
        }
        g_in.keys[kc] = true;
    }
}

- (void)keyUp:(NSEvent *)e {
    unsigned short kc = e.keyCode;
    if (kc < KC_COUNT) g_in.keys[kc] = false;
}

- (void)flagsChanged:(NSEvent *)e {
    NSEventModifierFlags f = e.modifierFlags;
    g_in.shift = (f & NSEventModifierFlagShift) != 0;
    g_in.ctrl  = (f & NSEventModifierFlagControl) != 0;
    g_in.alt   = (f & NSEventModifierFlagOption) != 0;
    g_in.cmd   = (f & NSEventModifierFlagCommand) != 0;
    // Cocoa swallows keyUp events while Cmd is held; don't let keys stick
    if (g_in.cmd) memset(g_in.keys, 0, sizeof g_in.keys);
}

- (void)updateMousePos:(NSEvent *)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    g_in.mouse_x = (float)(p.x * g_scale);
    g_in.mouse_y = (float)((self.bounds.size.height - p.y) * g_scale);
}

- (void)accumDeltas:(NSEvent *)e {
    g_in.mouse_dx += (float)e.deltaX;
    g_in.mouse_dy += (float)e.deltaY;
    [self updateMousePos:e];
}

- (void)mouseMoved:(NSEvent *)e        { [self accumDeltas:e]; }
- (void)mouseDragged:(NSEvent *)e      { [self accumDeltas:e]; }
- (void)rightMouseDragged:(NSEvent *)e { [self accumDeltas:e]; }
- (void)otherMouseDragged:(NSEvent *)e { [self accumDeltas:e]; }

- (void)mouseDown:(NSEvent *)e      { [self updateMousePos:e]; g_in.mdown[0] = true; g_in.mpressed[0] = true; }
- (void)mouseUp:(NSEvent *)e        { [self updateMousePos:e]; g_in.mdown[0] = false; g_in.mreleased[0] = true; }
- (void)rightMouseDown:(NSEvent *)e { g_in.mdown[1] = true; g_in.mpressed[1] = true; }
- (void)rightMouseUp:(NSEvent *)e   { g_in.mdown[1] = false; g_in.mreleased[1] = true; }
- (void)otherMouseDown:(NSEvent *)e { g_in.mdown[2] = true; g_in.mpressed[2] = true; }
- (void)otherMouseUp:(NSEvent *)e   { g_in.mdown[2] = false; g_in.mreleased[2] = true; }

- (void)scrollWheel:(NSEvent *)e {
    float d = (float)e.scrollingDeltaY;
    if (e.hasPreciseScrollingDeltas) d /= 12.0f;
    g_in.wheel += d;
}

@end

// ---------------------------------------------------------------- delegate

@interface AppDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property (strong) GameView *view;
@property (strong) NSTimer *timer;
@property (strong) NSWindow *window;
@end

@implementation AppDelegate
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a { return YES; }
- (void)windowWillClose:(NSNotification *)n { [NSApp terminate:nil]; }
- (void)applicationDidResignActive:(NSNotification *)n {
    platform_set_mouse_captured(false);
    g_in.focus_lost = true;
    memset(g_in.keys, 0, sizeof g_in.keys);
    memset(g_in.mdown, 0, sizeof g_in.mdown);
}
- (void)applicationWillTerminate:(NSNotification *)n {
    [self.timer invalidate];
    if (self.view) [[self.view openGLContext] makeCurrentContext];
    game_shutdown();
    platform_set_mouse_captured(false);
}
@end

// ---------------------------------------------------------------- offscreen

static int run_screenshot(const ShotOpts *o, const char *path) {
    CGLPixelFormatAttribute attrs[] = {
        kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_GL4_Core,
        kCGLPFAColorSize, (CGLPixelFormatAttribute)24,
        kCGLPFAAlphaSize, (CGLPixelFormatAttribute)8,
        kCGLPFADepthSize, (CGLPixelFormatAttribute)24,
        (CGLPixelFormatAttribute)0
    };
    CGLPixelFormatObj pf = NULL;
    GLint npix = 0;
    if (CGLChoosePixelFormat(attrs, &pf, &npix) != kCGLNoError || !pf) {
        fprintf(stderr, "screenshot: no pixel format\n");
        return 1;
    }
    CGLContextObj ctx = NULL;
    CGLError err = CGLCreateContext(pf, NULL, &ctx);
    CGLDestroyPixelFormat(pf);
    if (err != kCGLNoError || !ctx) {
        fprintf(stderr, "screenshot: context creation failed\n");
        return 1;
    }
    CGLSetCurrentContext(ctx);
    int rc = game_render_screenshot(o, path);
    CGLSetCurrentContext(NULL);
    CGLDestroyContext(ctx);
    return rc;
}

// ---------------------------------------------------------------- main

static void usage(void) {
    printf("FableCraft - a Minecraft-style voxel game\n\n"
           "  ./fablecraft                 play (windowed)\n"
           "  ./fablecraft --smoke N       play, auto-quit after N seconds\n"
           "  ./fablecraft --selftest      run headless self tests\n"
           "  ./fablecraft --screenshot out.png [opts]   offscreen render\n\n"
           "screenshot opts:\n"
           "  --seed N --pos X Y Z --look YAW PITCH --time T(0..1) --mode creative|survival\n"
           "  --state play|title|picker --health H --vd CHUNKS --size WxH --no-hud\n"
           "  --find-cave --underwater\n"
           "other:\n"
           "  --save-dir PATH (default ./saves)\n");
}

int main(int argc, char **argv) {
    ShotOpts o = {0};
    o.seed = 1337;
    o.yaw = 0; o.pitch = 0;
    o.day_t = 0.25f;
    o.hud = true;
    o.view_dist = 8;
    o.w = 1280; o.h = 720;
    o.health = 20;
    const char *shot_path = NULL;
    bool selftest = false;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(); return 0; }
        else if (!strcmp(a, "--selftest")) selftest = true;
        else if (!strcmp(a, "--smoke") && i + 1 < argc) {
            g_smoke_deadline = time_now() + atof(argv[++i]);
            g_smoke_auto = true;
        }
        else if (!strcmp(a, "--screenshot") && i + 1 < argc) shot_path = argv[++i];
        else if (!strcmp(a, "--seed") && i + 1 < argc) o.seed = strtoull(argv[++i], NULL, 10);
        else if (!strcmp(a, "--pos") && i + 3 < argc) {
            o.px = atof(argv[++i]); o.py = atof(argv[++i]); o.pz = atof(argv[++i]);
            o.has_pos = true;
        }
        else if (!strcmp(a, "--look") && i + 2 < argc) { o.yaw = (float)atof(argv[++i]); o.pitch = (float)atof(argv[++i]); }
        else if (!strcmp(a, "--time") && i + 1 < argc) o.day_t = (float)atof(argv[++i]);
        else if (!strcmp(a, "--mode") && i + 1 < argc) o.mode = !strcmp(argv[++i], "survival") ? 1 : 0;
        else if (!strcmp(a, "--state") && i + 1 < argc) {
            i++;
            if (!strcmp(argv[i], "title")) o.state = SHOT_TITLE;
            else if (!strcmp(argv[i], "picker")) o.state = SHOT_PICKER;
            else if (!strcmp(argv[i], "inventory") || !strcmp(argv[i], "inv")) o.state = SHOT_INV;
            else o.state = SHOT_PLAY;
        }
        else if (!strcmp(a, "--health") && i + 1 < argc) o.health = (float)atof(argv[++i]);
        else if (!strcmp(a, "--vd") && i + 1 < argc) o.view_dist = atoi(argv[++i]);
        else if (!strcmp(a, "--size") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &o.w, &o.h);
        else if (!strcmp(a, "--no-hud")) o.hud = false;
        else if (!strcmp(a, "--find-cave")) o.find_cave = true;
        else if (!strcmp(a, "--underwater")) o.underwater = true;
        else if (!strcmp(a, "--find-peak")) o.find_peak = true;
        else if (!strcmp(a, "--demo")) o.demo = true;
        else if (!strcmp(a, "--mobs")) o.mobs = true;
        else if (!strcmp(a, "--give")) o.give = true;
        else if (!strcmp(a, "--swing") && i + 1 < argc) o.swing = (float)atof(argv[++i]);
        else if (!strcmp(a, "--save-dir") && i + 1 < argc) g_save_root = argv[++i];
        else { fprintf(stderr, "unknown arg: %s (try --help)\n", a); return 2; }
    }

    if (selftest) return game_run_selftest();
    if (shot_path) return run_screenshot(&o, shot_path);

    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];

        NSMenu *bar = [NSMenu new];
        NSMenuItem *appItem = [NSMenuItem new];
        [bar addItem:appItem];
        NSMenu *appMenu = [NSMenu new];
        [appMenu addItemWithTitle:@"Quit FableCraft" action:@selector(terminate:) keyEquivalent:@"q"];
        appItem.submenu = appMenu;
        app.mainMenu = bar;

        NSRect rect = NSMakeRect(0, 0, 1280, 800);
        NSWindow *win = [[NSWindow alloc]
            initWithContentRect:rect
                      styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                 NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable)
                        backing:NSBackingStoreBuffered
                          defer:NO];
        win.title = @"FableCraft";
        [win center];

        NSOpenGLPixelFormatAttribute attrs[] = {
            NSOpenGLPFAOpenGLProfile, NSOpenGLProfileVersion4_1Core,
            NSOpenGLPFAColorSize, 24,
            NSOpenGLPFAAlphaSize, 8,
            NSOpenGLPFADepthSize, 24,
            NSOpenGLPFADoubleBuffer,
            NSOpenGLPFAAccelerated,
            0
        };
        NSOpenGLPixelFormat *pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];
        if (!pf) { fprintf(stderr, "no GL pixel format\n"); return 1; }
        GameView *view = [[GameView alloc] initWithFrame:rect pixelFormat:pf];
        view.wantsBestResolutionOpenGLSurface = YES;
        win.contentView = view;
        [win makeFirstResponder:view];
        win.acceptsMouseMovedEvents = YES;

        AppDelegate *del = [AppDelegate new];
        del.view = view;
        del.window = win;
        app.delegate = del;
        win.delegate = del;

        [win makeKeyAndOrderFront:nil];
        [app activateIgnoringOtherApps:YES];

        NSTimer *timer = [NSTimer timerWithTimeInterval:1.0 / 240.0
                                                 target:view
                                               selector:@selector(tick)
                                               userInfo:nil
                                                repeats:YES];
        [[NSRunLoop mainRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
        del.timer = timer;

        [app run];
    }
    return 0;
}
