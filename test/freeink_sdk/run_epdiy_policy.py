#!/usr/bin/env python3
"""Check production EPDiy refresh selection without panel hardware."""
# From the FreeInk SDK (libs/display/FreeInkDisplay/test/host), with this project's cases added.
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[2]/'freeink-sdk/libs/display/FreeInkDisplay'
source=(root/'src/driver/EpdiyDriver.cpp').read_text()
# The namespace block from kInkLevel to its close: level tables, the gray16
# mapping, the shared planners, drawFront and the deferred-pass machinery.
ns=source[source.index('constexpr uint8_t kInkLevel'):source.index('}  // namespace')]
# The table builder needs EPDiy's own types; the tables are checked below through g_quickLuts.
def cut(text,start,end):
 a=text.index(start);return text[:a]+text[text.index(end,a):]
ns=cut(ns,'#ifdef MY_WAVEFORM_HAS_TUNED\n// The calibration table clears','// Map a 16-level image')
w=ns.index('  static const EpdWaveformPhases phases')
ns=ns[:w]+'  static const EpdWaveform waveform=0;\n'+ns[ns.index('  if (!g_quickBuilt) {',w):]
a=source.index('void EpdiyDriver::display(')
b=source.index('void EpdiyDriver::copyGrayscaleLsb(',a)
g=source.index('bool EpdiyDriver::displayGray16Image(')
gray=source[g:source.index('PanelDriver& epdiyDriver()',g)]
code=r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <cstdlib>
#define MALLOC_CAP_SPIRAM 0
#define MALLOC_CAP_8BIT 0
static bool failAlloc;
static void* heap_caps_malloc(size_t n,int){return failAlloc?nullptr:malloc(n);}
static void heap_caps_free(void* p){free(p);}
struct EpdBus {};
struct PanelGeometry { uint16_t width; uint16_t height; uint16_t widthBytes; uint32_t bufferSize; };
enum class RefreshMode {Full,Half,Fast};
using EpdWaveform=int;
static int MY_WAVEFORM,fastWave,shortDWave,tunedWave;
static std::string calls;
static const EpdWaveform* selected;
static int lastMode;  // MODE_GC16 / MODE_DU of the last panel call
static bool g_started=true,g_basePending,g_resyncPending,g_firstFrameAllPixels,g_glassFromBeforeBoot,g_glassMatchesFront=true,g_grayApprox;
static unsigned changed;
static uint32_t expandFrame(const uint8_t*) {return changed;}
enum EpdDrawError {EPD_DRAW_SUCCESS=0, EPD_DRAW_EMPTY_LINE_QUEUE=1, FAILED=2, EPD_DRAW_FAILED_ALLOC=0x10};
static EpdDrawError drawError=EPD_DRAW_SUCCESS;
#define LOG_INF(tag, ...) ((void)std::printf(__VA_ARGS__))
#define LOG_ERR(tag, ...) ((void)0)
static int64_t fakeNowUs=0;
static int64_t esp_timer_get_time(){return fakeNowUs;}
// Upstream's rails hold power kPowerHoldUs after every frame. The timer never
// fires on the host, so '-' only appears via powerOffLocked (a failed draw);
// the first frame powers up and the rest ride the held rails.
using esp_timer_handle_t=void*;
static esp_timer_handle_t g_powerOffTimer=(void*)3;
static void esp_timer_stop(esp_timer_handle_t){}
constexpr int ESP_OK=0;
static int esp_timer_start_once(esp_timer_handle_t,uint64_t){return ESP_OK;}
static bool g_powered=false;
static void powerOffLocked(){if(g_powered)calls+='-';g_powered=false;}
static constexpr uint64_t kPowerHoldUs=1000*1000;
typedef int TickType_t;
static void epd_poweron(){calls+='+';}
static bool powerGood=true;
namespace metalioplus {bool panelPowerGood(){return powerGood;}}
static int epd_ambient_temperature(){return 25;}
static const EpdWaveform* my_waveform_fast(){return &fastWave;}
static const EpdWaveform* my_waveform_short_du(){return &shortDWave;}
static const EpdWaveform* my_waveform_tuned(){return &tunedWave;}
#define MY_WAVEFORM_HAS_TUNED 1
static void epd_hl_waveform(void*,const EpdWaveform* wave){selected=wave;}
static constexpr int MODE_GC16=0,MODE_DU=1;
static EpdDrawError epd_hl_update_screen(void*,int mode,int){calls+='D';lastMode=mode;return drawError;}
// DU runs through the every-pixel update too; 'D' marks it by its mode.
static EpdDrawError epd_hl_update_screen_full(void*,int mode,int){calls+=mode==MODE_DU?'D':'F';lastMode=mode;return drawError;}
static EpdDrawError epd_hl_update_screen_from_white(void*,int mode,int){assert(selected);calls+='R';lastMode=mode;return drawError;}
static EpdDrawError epd_clear_once_checked(){calls+='C';return EPD_DRAW_SUCCESS;}
static int epd_last_leading_skip(){return 0;}
static int epd_last_trailing_skip(){return 0;}
static int epd_width(){return 16;}
static int epd_height(){return 8;}
static uint8_t frontFb[64];
static uint8_t backFb[64];  // EPDiy's second plane: the clean-from-front rewrite targets it
static uint8_t* epd_hl_get_framebuffer(void*) {return frontFb;}
struct Hl {uint8_t* front_fb; uint8_t* back_fb;};
static Hl g_hl{frontFb,backFb};
// FreeRTOS stubs: the pass task never runs on the host, so the tests drive
// the worker's half of the protocol by hand through completeQueuedPass(),
// which gives one completion token per queued draw.
using TaskHandle_t=void*; using SemaphoreHandle_t=void*; using BaseType_t=int; using UBaseType_t=unsigned;
#define pdTRUE 1
#define pdPASS 1
#define portMAX_DELAY 0
#define pdMS_TO_TICKS(x) (x)
static int taskCreateOk=1;
static int delayedCompletion=0;
static int semTokens=0;  // binary semaphore: a give with a token pending is lost
static SemaphoreHandle_t xSemaphoreCreateBinary(){return (void*)2;}
static void vSemaphoreDelete(SemaphoreHandle_t){}
static BaseType_t xSemaphoreTake(SemaphoreHandle_t h,int){if(h==(void*)1)return 1;  // g_powerLock: always held
 if(delayedCompletion && --delayedCompletion==0) ++semTokens;
 if(semTokens<=0)return 0;
 --semTokens;return 1;}
static void xSemaphoreGive(SemaphoreHandle_t h){if(h==(void*)1)return;if(semTokens<1)++semTokens;}
static void completeQueuedPass(){xSemaphoreGive((void*)2);}
static uint32_t notified;
enum {eSetBits};
static void xTaskNotify(TaskHandle_t,uint32_t bits,int){notified|=bits;}
static int xTaskNotifyWait(uint32_t,uint32_t,uint32_t*,int){return 0;}
static BaseType_t xTaskCreatePinnedToCore(void(*)(void*),const char*,int,void*,UBaseType_t,TaskHandle_t* out,UBaseType_t){if(taskCreateOk)*out=(void*)1;return taskCreateOk;}
#define xTaskCreatePinnedToCoreWithCaps(f,n,s,a,p,o,c,caps) xTaskCreatePinnedToCore(f,n,s,a,p,o,c)
static SemaphoreHandle_t g_powerLock=(void*)1;  // mutex: take always succeeds on the host
struct Geometry {uint32_t bufferSize;};
struct EpdiyDriver {
 PanelGeometry geometry() const {return {16,8,8,16};}
 bool supportsAsyncDisplay() const;
 void display(EpdBus&,const uint8_t*,const uint8_t*,RefreshMode,bool);
 bool displayStart(EpdBus&,const uint8_t*,const uint8_t*,RefreshMode,bool);
 void displayFinish(EpdBus&,const uint8_t*);
 bool displayGray16Image(EpdBus&,const uint8_t*,bool,bool,bool=false);
 bool displayGray16ImageStart(EpdBus&,const uint8_t*,bool,bool,bool*);
 bool displayGray16Quick(EpdBus&,const uint8_t*,bool);
 void powerUpSoon();
};
static EpdiyDriver& epdiyDriver(){static EpdiyDriver d;return d;}
'''+ns+source[a:b]+gray+r'''
int main() {
 EpdBus bus; EpdiyDriver driver; uint8_t fb=0;
 auto clear=[&]() {calls.clear();selected=nullptr;lastMode=-1;};
 auto run=[&](RefreshMode mode) {clear();driver.display(bus,&fb,nullptr,mode,false);};
 // Blocking B/W path (worker creation disabled): DU on the short table for
 // small fast changes, reinforced GC16 above the quarter-screen threshold.
 taskCreateOk=0;g_passTask=0;g_passInFlight=false;
 changed=1;run(RefreshMode::Fast);assert(calls=="+D" && lastMode==MODE_DU && selected==&shortDWave);
 changed=4;run(RefreshMode::Fast);assert(calls=="D" && lastMode==MODE_DU && selected==&shortDWave);
 for(unsigned n : {5u,100000u}) {changed=n;run(RefreshMode::Fast);assert(calls=="F" && lastMode==MODE_GC16 && selected==&fastWave);}
 changed=0;run(RefreshMode::Fast);assert(calls=="");
 g_glassMatchesFront=false;changed=1;run(RefreshMode::Fast);assert(calls=="D");
 g_glassMatchesFront=true;
 // Half and Full drive every pixel through the built-in wave.
 run(RefreshMode::Half);assert(calls=="F" && selected==&MY_WAVEFORM);
 run(RefreshMode::Full);assert(calls=="F" && selected==&MY_WAVEFORM);
 // The first frame after boot drives the glass to white, then draws from
 // white: the glass may still show the image from before the boot.
 g_firstFrameAllPixels=true;changed=1;run(RefreshMode::Fast);assert(calls=="RR" && selected==&MY_WAVEFORM && !g_firstFrameAllPixels);
 powerGood=false;g_firstFrameAllPixels=true;run(RefreshMode::Fast);assert(g_firstFrameAllPixels && g_resyncPending);
 powerGood=true;run(RefreshMode::Fast);assert(calls=="+RR" && !g_firstFrameAllPixels);
 g_resyncPending=true;changed=1;run(RefreshMode::Fast);assert(calls=="F" && selected==&MY_WAVEFORM && !g_resyncPending);
 g_basePending=true;changed=1;run(RefreshMode::Fast);assert(!g_basePending);
 g_started=false;changed=1;run(RefreshMode::Fast);assert(calls=="");
 g_started=true;
 // Deferred B/W path: small fast changes queue a Du pass and return true;
 // nothing-at-all and power-down requests complete inline instead.
 taskCreateOk=1;g_passTask=0;g_passInFlight=false;
 clear();changed=1;assert(driver.displayStart(bus,&fb,nullptr,RefreshMode::Fast,false));
 assert(calls=="" && g_passInFlight && g_queuedDraw==Draw::Du && !g_queuedGrayApprox);
 completeQueuedPass();
 clear();changed=100000;assert(driver.displayStart(bus,&fb,nullptr,RefreshMode::Fast,false));
 assert(calls=="" && g_queuedDraw==Draw::Gc16Reinforced);
 completeQueuedPass();
 clear();changed=0;g_glassMatchesFront=true;assert(!driver.displayStart(bus,&fb,nullptr,RefreshMode::Fast,false));
 assert(calls=="" && !g_passInFlight);
 driver.displayFinish(bus,&fb);  // no flight pending: the worker's completions ran by hand
 clear();changed=1;assert(!driver.displayStart(bus,&fb,nullptr,RefreshMode::Fast,true));
 assert(calls=="D");  // a turnOff request completes inline, never deferred
 // No worker at all: the start falls back to the inline blocking draw.
 taskCreateOk=0;g_passTask=0;g_passInFlight=false;
 clear();changed=1;assert(!driver.displayStart(bus,&fb,nullptr,RefreshMode::Fast,false) && calls=="D");
 // 16-level images, blocking path.
 taskCreateOk=0;g_passTask=0;g_passInFlight=false;
 uint8_t image[64]={0xB1,0xF0};  // ink 11,1 then 15,0; the rest white
 g_started=false;clear();assert(!driver.displayGray16Image(bus,image,true,false) && calls=="");
 g_started=true;g_glassMatchesFront=true;
 g_basePending=true;calls.clear();
 assert(driver.displayGray16Image(bus,image,true,false) && calls=="F" && selected==&MY_WAVEFORM && !g_basePending);
 assert(frontFb[0]==0xD4 && frontFb[1]==0xF0 && frontFb[2]==0xFF);
 assert(!driver.displayGray16Image(bus,nullptr,true,false) && calls=="F");
 // fast: an unchanged image draws nothing at all.
 calls.clear();assert(driver.displayGray16Image(bus,image,true,true) && calls=="");
 // A small fast change takes the whole-panel pass, never DU.
 image[3]=0x08;calls.clear();
 assert(driver.displayGray16Image(bus,image,true,true) && calls=="F");
 assert(frontFb[3]==0x6F && selected==&fastWave && !g_grayApprox && g_glassMatchesFront);
 calls.clear();assert(driver.displayGray16Image(bus,image,true,true) && calls=="");  // now a true no-op
 g_glassMatchesFront=false;calls.clear();assert(driver.displayGray16Image(bus,image,true,true) && calls=="F");
 g_resyncPending=true;calls.clear();assert(driver.displayGray16Image(bus,image,true,true) && calls=="F" && selected==&MY_WAVEFORM && !g_resyncPending);
 drawError=FAILED;calls.clear();assert(!driver.displayGray16Image(bus,image,true,false));drawError=EPD_DRAW_SUCCESS;
 // Calibration table in use: the tuned mapping, tuned for small and large
 // changes alike (no DU for 16-level images).
 // The B/W frames above left built-in ink on the glass, so the first
 // calibrated image clears from the recorded level, not the small-change path.
 g_tuned=true;g_glassMatchesFront=true;uint8_t direct[64]={0xB1,0xF0};
 calls.clear();assert(driver.displayGray16Image(bus,direct,true,true) && calls=="CF");
 assert(frontFb[0]==0xE4 && frontFb[1]==0xF0 && frontFb[2]==0xFF);
 for(int i=10;i<26;++i) direct[i]=0x21;  // 16 changed bytes: a small change
 calls.clear();assert(driver.displayGray16Image(bus,direct,true,true) && calls=="F" && selected==&tunedWave);
 for(int i=30;i<47;++i) direct[i]=0x21;  // 17 more: a large change
 calls.clear();assert(driver.displayGray16Image(bus,direct,true,true) && calls=="F" && selected==&tunedWave);
 calls.clear();assert(driver.displayGray16Image(bus,direct,true,false) && calls=="CR");  // clean from white
 g_resyncPending=true;calls.clear();assert(driver.displayGray16Image(bus,direct,true,true) && calls=="F" && selected==&MY_WAVEFORM && !g_resyncPending);
 // Builtin-table ink (an every-pixel or changed-pixels frame) sits deeper than
 // the calibration table's clearing reaches: the next image clears it from the
 // recorded level when the glass matches, or from a cleared screen otherwise.
 g_builtinInk=true;g_glassMatchesFront=true;calls.clear();
 assert(driver.displayGray16Image(bus,direct,true,true) && calls=="CF");
 g_glassMatchesFront=false;calls.clear();assert(driver.displayGray16Image(bus,direct,true,false) && calls=="CR");
 g_builtinInk=false;g_glassMatchesFront=true;g_grayApprox=false;calls.clear();
 assert(driver.displayGray16Image(bus,direct,true,true) && calls=="");
 // The first frame under calibration takes the table's own clean pass (clear
 // once, then from white), not the built-in wave.
 g_firstFrameAllPixels=true;calls.clear();
 assert(driver.displayGray16Image(bus,direct,true,true) && calls=="CR" && !g_firstFrameAllPixels);
 // The frame from before the boot gets the full table's white pass ahead of the clear cycle.
 g_firstFrameAllPixels=g_glassFromBeforeBoot=true;calls.clear();
 assert(driver.displayGray16Image(bus,direct,true,true) && calls=="RCR" && !g_glassFromBeforeBoot);
 // No memory for the white pass: the frame fails and stays owed its cleanup.
 g_firstFrameAllPixels=g_glassFromBeforeBoot=true;failAlloc=true;calls.clear();
 assert(!driver.displayGray16Image(bus,direct,true,true) && calls=="" && g_glassFromBeforeBoot && g_firstFrameAllPixels);
 failAlloc=false;assert(driver.displayGray16Image(bus,direct,true,true) && calls=="RCR");
 // A completed pass and a late worker each contribute exactly one completion.
 semTokens=0;g_passTask=(void*)1;g_passInFlight=false;
 clear();changed=1;
 assert(driver.displayStart(bus,&fb,nullptr,RefreshMode::Fast,false));  // pass A queued
 completeQueuedPass();  // A completes with no waiter: its token stays given
 g_resyncPending=false;
 assert(driver.displayStart(bus,&fb,nullptr,RefreshMode::Fast,false));  // pass B queued
 delayedCompletion=2;
 driver.displayFinish(bus,&fb);
 assert(!delayedCompletion && !semTokens && !g_passInFlight);
 g_resyncPending=false;g_glassMatchesFront=true;g_passInFlight=false;
 // Inline gray draw with no worker: the consumed flag reports whether the
 // image reached the glass, so the facade's async entry can return false on
 // failure and the caller falls back instead of keeping a stale screen.
 taskCreateOk=0;g_passTask=0;g_passInFlight=false;
 uint8_t inlineImg[64];memcpy(inlineImg,direct,sizeof(inlineImg));inlineImg[9]=0x21;  // a gray byte changes
 drawError=FAILED;bool consumed=false;
 assert(!driver.displayGray16ImageStart(bus,inlineImg,true,true,&consumed) && !consumed);
 drawError=EPD_DRAW_SUCCESS;consumed=false;inlineImg[10]=0x21;
 assert(!driver.displayGray16ImageStart(bus,inlineImg,true,true,&consumed) && consumed);
 // 16-level deferred start: small changes queue the tuned pass too.
 taskCreateOk=1;g_passTask=0;g_passInFlight=false;g_tuned=true;
 uint8_t queued[64];memcpy(queued,direct,sizeof(queued));queued[5]=0x21;  // one gray byte changes
 calls.clear();
 assert(driver.displayGray16ImageStart(bus,queued,true,true,&consumed));
 assert(consumed && calls=="" && g_passInFlight && g_queuedDraw==Draw::Tuned && !g_queuedGrayApprox);
 completeQueuedPass();
 calls.clear();memset(queued,0x00,sizeof(queued));  // every byte changes: whole-panel tuned
 assert(driver.displayGray16ImageStart(bus,queued,true,true,&consumed));
 assert(consumed && calls=="" && g_passInFlight && g_queuedDraw==Draw::Tuned && !g_queuedGrayApprox);
 completeQueuedPass();
 const uint8_t readOnly[64]={0x21};
 assert(driver.displayGray16Image(bus,readOnly,true,false,true) && frontFb[0]==0x12);
 // Typing frames. Changed pixels land on black or on the white that the next
 // image clears once more; grays that stay are left alone.
 taskCreateOk=0;g_passTask=0;g_passInFlight=false;g_glassMatchesFront=true;g_builtinInk=g_grayApprox=false;
 const auto quick=[&](const uint8_t* levels){calls.clear();return driver.displayGray16Quick(bus,levels,false);};
 uint8_t typed[64]={0x1F,0x11};  // ink 1 beside black, then a gray pair; the rest white
 assert(driver.displayGray16Image(bus,typed,true,true));
 assert(quick(typed) && calls=="");
 typed[0]=0x10;  // black goes white, its gray neighbour stays
 typed[2]=0x5A;  // white goes to a light and a dark gray: white (stays 15) and black
 typed[3]=0x0F;  // white, and white turning black
 assert(quick(typed) && calls=="D" && lastMode==MODE_DU);
 assert(frontFb[0]==0xDE && frontFb[1]==0xEE && frontFb[2]==0x0F && frontFb[3]==0x0F && frontFb[4]==0xFF);
 memcpy(backFb,frontFb,sizeof(backFb));
 assert(quick(typed) && calls=="");  // nothing left that such a frame can show
 typed[3]=0x00;assert(quick(typed) && calls=="D" && frontFb[3]==0xDF);
 // The next image sees every such pixel as changed and draws its real level.
 calls.clear();assert(driver.displayGray16Image(bus,typed,true,true) && calls=="F" && selected==&tunedWave);
 assert(frontFb[0]==0xFE && frontFb[2]==0x5A && frontFb[3]==0xFF);
 // The table: ten pushes to black, eight to white, two on white that stays, none on anything else that stays.
 const auto pushes=[](int to,int from,int action){int n=0;for(auto& phase:g_quickLuts)n+=((phase[to][from/4]>>(6-2*(from%4)))&3)==action;return n;};
 for(int from=0;from<16;++from){
  assert(pushes(0,from,1)==(from?10:0) && pushes(0,from,2)==0);
  assert(pushes(13,from,2)==(from==13?0:8) && pushes(13,from,1)==0);
  if(from!=0 && from!=13) assert(pushes(from,from,1)==0 && pushes(from,from,2)==(from==15?2:0));
 }
 // The gray of a pressed control, with the calibration table's own pushes: six to black and two back on paper, and
 // for black in night mode the two back alone.
 const uint8_t press[2][3]={{6,2,9},{10,2,10}};
 memcpy(g_tunedPaths[5],press[0],3);memcpy(g_tunedPaths[10],press[1],3);g_tunedPaths[15][0]=10;g_quickBuilt=false;
 uint8_t page[64]={};page[1]=0xFF;page[2]=0x33;
 assert(driver.displayGray16Image(bus,page,true,true));
 page[0]=0x55;page[1]=0xFA;page[2]=0x55;
 assert(quick(page) && calls=="D");
 assert(frontFb[0]==0xAA && frontFb[1]==0x50 && frontFb[2]==0xDD);  // a light gray plate turns white instead
 assert(quick(page)==true);
 for(int from : {13,15}) assert(pushes(10,from,1)==6 && pushes(10,from,2)==2);
 assert(pushes(5,0,1)==0 && pushes(5,0,2)==2);
 for(int from=0;from<16;++from){
  if(from!=13 && from!=15) assert(pushes(10,from,1)==0 && pushes(10,from,2)==0);
  if(from!=0) assert(pushes(5,from,1)==0 && pushes(5,from,2)==0);
 }
 page[0]=0;assert(quick(page) && frontFb[0]==0xDD);  // and back to paper
 // A table whose gray takes longer than a quick frame has: black or white as before.
 g_tunedPaths[5][0]=9;g_quickBuilt=false;page[3]=0x55;assert(quick(page) && frontFb[3]==0xFF);
 page[2]=page[3]=0;calls.clear();assert(driver.displayGray16Image(bus,typed,true,true));
 // Not over a glass that owes another pass first.
 typed[5]=0xFF;
 for(bool* owes : {&g_builtinInk,&g_grayApprox,&g_firstFrameAllPixels,&g_resyncPending,&g_basePending}){
  *owes=true;assert(!quick(typed) && calls=="");*owes=false;
 }
 g_glassMatchesFront=false;assert(!quick(typed) && calls=="");g_glassMatchesFront=true;
 g_tuned=false;assert(!quick(typed) && calls=="");g_tuned=true;
 // A failed one is reported, and the image that follows is drawn.
 drawError=FAILED;assert(!quick(typed) && !g_glassMatchesFront);drawError=EPD_DRAW_SUCCESS;
 calls.clear();assert(driver.displayGray16Image(bus,typed,true,true) && calls=="F" && g_glassMatchesFront);
 // Power ahead of a frame: asked of the worker, and the frame then rides it.
 notified=0;driver.powerUpSoon();assert(!notified);
 g_passTask=(void*)1;driver.powerUpSoon();assert(notified==kNotifyPowerUp);g_passTask=0;
 powerOffLocked();calls.clear();powerUpNow();powerUpNow();assert(calls=="+" && g_powered);
 typed[6]=0xFF;assert(driver.displayGray16Quick(bus,typed,false) && calls=="+D");
 g_tuned=false;
 assert(driver.displayGray16Image(bus,readOnly,true,false,true) && frontFb[0]==(kInkLevel[13] | (kInkLevel[14]<<4)));
 puts("EPDiy refresh policy: DU small changes, deferred start/finish, gray16 snap convergence, thresholds and cleanup passed");
}
'''
code='#include <initializer_list>\n'+code
with tempfile.TemporaryDirectory(prefix='epdiy-policy-') as tmp:
 p=Path(tmp);(p/'test.cpp').write_text(code)
 subprocess.run(['c++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(p/'test.cpp'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
