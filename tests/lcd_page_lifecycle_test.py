"""Host smoke test of actual LCD page-building/lifecycle and filter code.
Mocks LVGL object operations; this does not verify the physical display.
Run from the repository root: python3 tests/lcd_page_lifecycle_test.py
"""
from pathlib import Path
import subprocess
import tempfile

source = Path("src/main.cpp").read_text()
def extract(start, end):
    return source[source.index(start):source.index(end, source.index(start))]
code = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <memory>
#include <string>
#include <vector>
#include <algorithm>
using String=std::string;
struct lv_obj_t { lv_obj_t *parent=nullptr; bool alive=true, hidden=false; };
struct lv_event_t { intptr_t arg; };
using lv_event_cb_t=void(*)(lv_event_t*);
std::vector<std::unique_ptr<lv_obj_t>> objects;
lv_obj_t* lv_obj_create(lv_obj_t* p) {
 assert(!p||p->alive);
 objects.emplace_back(new lv_obj_t);
 objects.back()->parent=p;
 return objects.back().get();
}
lv_obj_t* lv_obj_get_parent(lv_obj_t* p){assert(p&&p->alive);return p->parent;}
bool isChild(lv_obj_t* p,lv_obj_t* root){
 for(p=p->parent;p;p=p->parent)if(p==root)return true;
 return false;
}
void lv_obj_clean(lv_obj_t* root){
 assert(root&&root->alive);
 for(auto &p:objects)if(p->alive&&isChild(p.get(),root))p->alive=false;
}
void lv_obj_set_hidden(lv_obj_t* p,bool hidden){assert(p&&p->alive);p->hidden=hidden;}
void* lv_event_get_user_data(lv_event_t* e){return (void*)e->arg;}
lv_obj_t* lv_line_create(lv_obj_t* p){return lv_obj_create(p);}
lv_obj_t* makeLabel(lv_obj_t* p,const char*,int,int){return lv_obj_create(p);}
lv_obj_t* makeButton(lv_obj_t* p,const char*,int,int,int,lv_event_cb_t,intptr_t){
 return lv_obj_create(lv_obj_create(p));
}
#define MOCK(name) template<class... T> void name(lv_obj_t* p,T...){assert(p&&p->alive);}
MOCK(lv_obj_set_width) MOCK(lv_label_set_long_mode) MOCK(lv_obj_set_style_bg_color)
MOCK(lv_obj_set_style_text_color) MOCK(lv_obj_set_pos) MOCK(lv_obj_set_size)
MOCK(lv_obj_set_style_line_color) MOCK(lv_obj_set_style_line_width) MOCK(lv_obj_set_style_radius)
MOCK(lv_obj_set_style_border_width) MOCK(lv_obj_set_style_pad_all) MOCK(lv_obj_set_scrollable)
MOCK(lv_label_set_text) MOCK(lv_obj_scroll_to_y)
#define CB(name) void name(lv_event_t*){}
CB(adjustSlope) CB(adjustLevel) CB(adjustHysteresis) CB(touchManualMode)
CB(lcdRegulationToggle) CB(nextDay) CB(nextPhase) CB(adjustPhase) CB(togglePhase)
CB(toggleSchedule) CB(adjustScheduleRoom) CB(adjustHolidayDate) CB(toggleHoliday)
CB(adjustHolidayTemp) CB(lcdMixerCommand) CB(lcdMixerSetting) CB(lcdPumpSetting)
CB(touchManualOutputs) CB(lcdSensorSetting) CB(lcdDisplaySetting) CB(touchCalButton)
CB(lcdExtensionCommand)
int lv_color_hex(int c){return c;}
enum {LV_LABEL_LONG_WRAP,LV_RADIUS_CIRCLE,LV_ANIM_OFF};
static constexpr int GX=42,GY=12,GW=390,GH=90;
struct Extensions {
 bool s=false,m=false; bool sensors(){return s;} bool mixer(){return m;}
 int flags(){return s+2*m;}
} extensions;
struct SerialMock {template<class... T> void printf(const char*,T...){} } Serial;
void printDisplayMemory(const char*){}
template<class T> T constrain(T v,T a,T b){return std::max(a,std::min(v,b));}
'''
code += extract('static lv_obj_t *statusLabel=', 'static void setOperatingMode(')
code += 'static lv_obj_t* regulationButtonLabel=nullptr;\n'
code += extract('static void selectTab(int index){', 'static void nextDay(')
code += extract('static void resetPagePointers(){', 'static void initDisplay(){')
code += extract('static void refreshExtensionLayout(){', 'static void refreshDisplay(){')
code += r'''
static void refreshDisplay(){refreshExtensionLayout();}
void checkPointers(){
 for(int i=0;i<PageCount;i++){
   assert(pages[i]==(i==activeTab?lcdPageRoot:nullptr));
   if(pageInfo[i])assert(pageInfo[i]->alive&&i==activeTab);
   if(menuButtons[i])assert(menuButtons[i]->alive&&activeTab==Menu);
 }
 for(auto p:temperatureTiles)if(p)assert(p->alive&&activeTab==Overview);
 for(auto p:temperatureCards)if(p)assert(p->alive&&activeTab==Overview);
 for(auto p:{curveLine,marker,graphLabel,boilerLine,targetLine,tempLabel,statsLabel})
  if(p)assert(p->alive&&activeTab==Curve);
 if(schedInfo)assert(schedInfo->alive&&activeTab==Schedule);
 if(holidayInfo)assert(holidayInfo->alive&&activeTab==Holiday);
 if(overviewInfo)assert(overviewInfo->alive&&activeTab==Overview);
}
'''
code += extract('static constexpr uint16_t TEMP_FILTER_CAPACITIES', 'bool adsPing(){')
code += r'''
int main(){
 auto screen=lv_obj_create(nullptr);
 lcdPageRoot=lv_obj_create(screen);
 pageTitle=lv_obj_create(screen);
 lcdReady=true;
 for(int round=0;round<4;round++){
  extensions.s=round!=0;extensions.m=round>=2;
  for(int page=0;page<PageCount;page++){
   int old=activeTab;
   lv_event_t e{page};tabClick(&e);
   assert(activeTab==old); // queued, never deletes within the callback
   lcdPageService();
   assert(activeTab==(page==Mixer&&!extensions.m?System:page));
   checkPointers();
   assert(lcdPageRoot->alive&&pageTitle->alive);
   if(activeTab==Menu)assert(menuButtons[Mixer]->hidden==!extensions.m);
   if(activeTab==Overview)assert(temperatureCards[4]->hidden==!extensions.s);
  }
 }
 selectTab(Mixer);lcdPageService();assert(activeTab==Mixer);
 extensions.m=false;refreshDisplay();assert(activeTab==Mixer);
 lcdPageService();assert(activeTab==System);checkPointers();
 for(int ch=0;ch<5;ch++){
  std::deque<float> q;
  for(int n=0;n<4000;n++){
   if(n==1700||n==2500||n==3000){
    tempFilterSeconds[ch]=n==1700?0:n==2500?13:TEMP_FILTER_CAPACITIES[ch]*1.5;
    clearTempFilter(ch);q.clear();
   }else if(n==0){tempFilterSeconds[ch]=TEMP_FILTER_CAPACITIES[ch]*1.5;}
   auto value=float(n%100);
   q.push_back(value);
   unsigned wanted=std::max(1u,(tempFilterSeconds[ch]*1000u+1499u)/1500u);
   while(q.size()>wanted)q.pop_front();
   float sum=0;for(auto x:q)sum+=x;
   assert(std::fabs(smoothTemperature(ch,value)-sum/q.size())<0.0001);
  }
 }
 puts("LCD: all pages, deferred switching, extension visibility and disabled mixer; all five filter rings OK");
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/"test.cpp"
    p.write_text(code)
    executable=Path(d)/"test"
    subprocess.run(["g++","-std=c++11","-Wall","-Wextra",str(p),"-o",str(executable)],check=True)
    subprocess.run([str(executable)],check=True)
