// Host check of PatcherController (all edits go through PatchModel::apply) and PatcherView geometry.
#include "InputEvent.h"
#include "PatcherController.h"
#include "PatcherView.h"
#include <cstdio>
#include <string>
#include <vector>
using namespace modular; using namespace modular::model; using namespace modular::ui;
using input::Event; using input::Source;
static int fails=0, checks=0;
#define CHECK(c) do{++checks; if(!(c)){std::printf("FAIL %d: %s\n",__LINE__,#c);++fails;}}while(0)

struct RecCanvas : Canvas {
    int rects=0, lines=0, texts=0, begins=0, ends=0; int maxX=0,maxY=0;
    void begin() override {++begins;} void end() override {++ends;}
    void fillRect(int x0,int y0,int x1,int y1,uint32_t) override {++rects; if(x1>maxX)maxX=x1; if(y1>maxY)maxY=y1; CHECK(x0<=x1&&y0<=y1);}
    void line(int,int,int,int,int,uint32_t) override {++lines;}
    void text(int,int,uint8_t,uint16_t,const char*,uint32_t) override {++texts;}
};
static void push(PatcherController&c,uint8_t b){c.handle(Event{Source::kButtonPush,b,0});c.handle(Event{Source::kButtonRelease,b,0});}
static void shiftPush(PatcherController&c,uint8_t b){c.handle(Event{Source::kButtonPush,input::key::kShift,0});push(c,b);c.handle(Event{Source::kButtonRelease,input::key::kShift,0});}
int main(){
    PatchModel m; PatcherController c(m);
    // cursor clamps
    for(int i=0;i<20;i++) push(c,input::key::kLeft);
    CHECK(c.column()==0);
    for(int i=0;i<20;i++) push(c,input::key::kRight);
    CHECK(c.column()==11);
    for(int i=0;i<10;i++) push(c,input::key::kUp);
    CHECK(c.row()==0);
    // page change clamps
    for(int i=0;i<6;i++) shiftPush(c,input::key::kRight);
    CHECK(c.page()==3);
    for(int i=0;i<6;i++) shiftPush(c,input::key::kLeft);
    CHECK(c.page()==0);
    // wide module (index 3) does not fit at column 11: edit rejected, model unchanged
    push(c,input::key::kInsert); CHECK(c.mode()==PatcherMode::kChooseModule);
    for(int i=0;i<3;i++) push(c,input::key::kDown);
    push(c,input::key::kInsert);
    CHECK(m.moduleCount()==0);
    // cancel and place a module on its own
    if(c.mode()==PatcherMode::kChooseModule) push(c,input::key::kDelete);
    CHECK(c.mode()==PatcherMode::kNavigate);
    for(int i=0;i<11;i++) push(c,input::key::kLeft);
    push(c,input::key::kInsert); while(c.chooserIndex()!=0) push(c,input::key::kUp); push(c,input::key::kInsert);
    CHECK(m.moduleCount()==1);
    // Insert on an occupied cell does not open the chooser
    push(c,input::key::kInsert); CHECK(c.mode()==PatcherMode::kNavigate);
    // Delete removes it
    push(c,input::key::kDelete); CHECK(m.moduleCount()==0); CHECK(m.checkInvariants());
    // Pads are ignored
    c.handle(Event{Source::kPadPush,5,0}); CHECK(m.moduleCount()==0);
    // View: draws, begin/end balanced, stays on screen
    RecCanvas rc; drawPatcher(c,rc);
    CHECK(rc.begins==1&&rc.ends==1); CHECK(rc.rects>=10); CHECK(rc.texts>0);
    CHECK(rc.maxX<=800&&rc.maxY<=480);
    std::printf("patcher check: %d checks, %d failures\n",checks,fails);
    return fails?1:0;
}
