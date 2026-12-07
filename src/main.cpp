#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/CCDirector.hpp>
#include <Geode/fmod/fmod.hpp>
#include <Windows.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string_view>
#include <vector>
#include "Core.hpp"
#include "Process.hpp"
#include "Wav.hpp"

using namespace geode::prelude;
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;
namespace ss {
static Config settings(){
 auto* m=Mod::get();int p=int(m->getSettingValue<int64_t>("preset"));auto c=preset(p);
 if(p==3){c.width=int(m->getSettingValue<int64_t>("width"));c.height=int(m->getSettingValue<int64_t>("height"));c.fps=int(m->getSettingValue<int64_t>("fps"));c.codec=Codec(m->getSettingValue<int64_t>("encoder"));c.quality=int(m->getSettingValue<int64_t>("quality"));}
 c.tail=int(m->getSettingValue<int64_t>("tail"));c.hideHud=m->getSettingValue<bool>("hide-hud");c.hideAudio=m->getSettingValue<bool>("hide-audio-graphics");c.autoMerge=m->getSettingValue<bool>("auto-merge");c.validate();return c;
}
static std::wstring exe(){return fs::u8path(Mod::get()->getSettingValue<std::string>("ffmpeg")).wstring();}
// Dynamically load modern GL entry points from the active game context, independently of GLEW linkage.
namespace gl {
constexpr GLenum FRAMEBUFFER=0x8D40, FRAMEBUFFER_BINDING=0x8CA6, RENDERBUFFER=0x8D41, RENDERBUFFER_BINDING=0x8CA7, COLOR_ATTACHMENT0=0x8CE0, DEPTH_STENCIL_ATTACHMENT=0x821A, DEPTH24_STENCIL8=0x88F0, COMPLETE=0x8CD5, RGBA8=0x8058, PACK_BUFFER=0x88EB, PACK_BUFFER_BINDING=0x88ED, READ_FRAMEBUFFER=0x8CA8, DRAW_FRAMEBUFFER=0x8CA9, READ_BINDING=0x8CAA;
template<class T>T load(const char* n){auto p=wglGetProcAddress(n);auto val=reinterpret_cast<uintptr_t>(p);if(val<=3||val==uintptr_t(-1))throw std::runtime_error(std::string("Missing OpenGL function: ")+n);return reinterpret_cast<T>(p);}
using Gen=void(APIENTRY*)(GLsizei,GLuint*);using Del=void(APIENTRY*)(GLsizei,const GLuint*);using Bind=void(APIENTRY*)(GLenum,GLuint);using TexAttach=void(APIENTRY*)(GLenum,GLenum,GLenum,GLuint,GLint);using RBStorage=void(APIENTRY*)(GLenum,GLenum,GLsizei,GLsizei);using RBAttach=void(APIENTRY*)(GLenum,GLenum,GLenum,GLuint);using Check=GLenum(APIENTRY*)(GLenum);
struct API {Gen genF,genR;Del delF,delR;Bind bindF,bindR,bindBuffer;TexAttach attachT;RBStorage storageR;RBAttach attachR;Check check;
 API():genF(load<Gen>("glGenFramebuffers")),genR(load<Gen>("glGenRenderbuffers")),delF(load<Del>("glDeleteFramebuffers")),delR(load<Del>("glDeleteRenderbuffers")),bindF(load<Bind>("glBindFramebuffer")),bindR(load<Bind>("glBindRenderbuffer")),bindBuffer(load<Bind>("glBindBuffer")),attachT(load<TexAttach>("glFramebufferTexture2D")),storageR(load<RBStorage>("glRenderbufferStorage")),attachR(load<RBAttach>("glFramebufferRenderbuffer")),check(load<Check>("glCheckFramebufferStatus")){}
};
}
class Target {
 std::unique_ptr<gl::API> api;GLuint fbo=0,tex=0,depth=0;int w=0,h=0;
public:
 void close(){if(api){if(depth)api->delR(1,&depth);if(fbo)api->delF(1,&fbo);if(tex)glDeleteTextures(1,&tex);}depth=fbo=tex=0;api.reset();}
 void open(Config c){close();api=std::make_unique<gl::API>();w=c.width;h=c.height;GLint max=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&max);if(w>max||h>max)throw std::runtime_error("Resolution exceeds GL_MAX_TEXTURE_SIZE");
  GLint draw=0,read=0,oldTex=0,oldR=0;glGetIntegerv(gl::FRAMEBUFFER_BINDING,&draw);glGetIntegerv(gl::READ_BINDING,&read);glGetIntegerv(GL_TEXTURE_BINDING_2D,&oldTex);glGetIntegerv(gl::RENDERBUFFER_BINDING,&oldR);
  api->genF(1,&fbo);api->bindF(gl::FRAMEBUFFER,fbo);glGenTextures(1,&tex);glBindTexture(GL_TEXTURE_2D,tex);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);glTexImage2D(GL_TEXTURE_2D,0,gl::RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);api->attachT(gl::FRAMEBUFFER,gl::COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
  api->genR(1,&depth);api->bindR(gl::RENDERBUFFER,depth);api->storageR(gl::RENDERBUFFER,gl::DEPTH24_STENCIL8,w,h);api->attachR(gl::FRAMEBUFFER,gl::DEPTH_STENCIL_ATTACHMENT,gl::RENDERBUFFER,depth);
  auto status=api->check(gl::FRAMEBUFFER);api->bindF(gl::DRAW_FRAMEBUFFER,draw);api->bindF(gl::READ_FRAMEBUFFER,read);api->bindR(gl::RENDERBUFFER,oldR);glBindTexture(GL_TEXTURE_2D,oldTex);
  if(status!=gl::COMPLETE){close();throw std::runtime_error("Offscreen framebuffer incomplete");}
 }
 std::vector<unsigned char> frame(PlayLayer* layer,bool hideHud){
  std::vector<unsigned char> pixels(size_t(w)*h*4);GLint draw=0,read=0,vp[4]{},pack=0,packBuffer=0;GLfloat clear[4]{};GLboolean color[4]{},depthMask{};auto scissor=glIsEnabled(GL_SCISSOR_TEST);glGetIntegerv(gl::FRAMEBUFFER_BINDING,&draw);glGetIntegerv(gl::READ_BINDING,&read);glGetIntegerv(GL_VIEWPORT,vp);glGetIntegerv(GL_PACK_ALIGNMENT,&pack);glGetIntegerv(gl::PACK_BUFFER_BINDING,&packBuffer);glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);glGetBooleanv(GL_COLOR_WRITEMASK,color);glGetBooleanv(GL_DEPTH_WRITEMASK,&depthMask);
  api->bindF(gl::FRAMEBUFFER,fbo);glViewport(0,0,w,h);glDisable(GL_SCISSOR_TEST);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glDepthMask(GL_TRUE);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT|GL_STENCIL_BUFFER_BIT);
  auto* hud=layer->m_uiLayer;bool wasVisible=hud&&hud->isVisible();if(hideHud&&hud)hud->setVisible(false);
  // Render only the game layer, not the director's scene-level overlays. This uses the game's current projection.
  layer->visit();if(hideHud&&hud)hud->setVisible(wasVisible);
  api->bindF(gl::READ_FRAMEBUFFER,fbo);api->bindBuffer(gl::PACK_BUFFER,0);glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());auto err=glGetError();
  api->bindBuffer(gl::PACK_BUFFER,packBuffer);glPixelStorei(GL_PACK_ALIGNMENT,pack);api->bindF(gl::DRAW_FRAMEBUFFER,draw);api->bindF(gl::READ_FRAMEBUFFER,read);glViewport(vp[0],vp[1],vp[2],vp[3]);if(scissor)glEnable(GL_SCISSOR_TEST);else glDisable(GL_SCISSOR_TEST);glColorMask(color[0],color[1],color[2],color[3]);glDepthMask(depthMask);glClearColor(clear[0],clear[1],clear[2],clear[3]);
  if(err!=GL_NO_ERROR)throw std::runtime_error("OpenGL error during capture: "+std::to_string(err));return pixels;
 }
};
// Single producer (FMOD mixer) / single consumer (game thread), bounded nonblocking buffer.
class AudioTap {
 static constexpr size_t CAP=1u<<20;
 std::vector<float> ring=std::vector<float>(CAP);std::atomic<uint64_t> head=0,tail=0;std::atomic<bool> enabled=false,bad=false;
 FMOD::ChannelGroup* master=nullptr;FMOD::DSP* dsp=nullptr;FMODAudioEngine* engine=nullptr;
 float music=1,sfx=1;bool volumeSet=false,wavOpen=false;Wav wav;
 static FMOD_RESULT F_CALLBACK capture(FMOD_DSP_STATE*,float* in,float* out,unsigned int length,int channels,int* outchannels){
  if(outchannels&&out&&in){*outchannels=channels;if(in!=out)std::memcpy(out,in,size_t(length)*channels*sizeof(float));}
  auto& a=instance();if(!a.enabled.load(std::memory_order_acquire))return FMOD_OK;
  if(channels!=2||!in){a.bad=true;return FMOD_OK;}size_t n=size_t(length)*2;auto h=a.head.load(std::memory_order_relaxed),t=a.tail.load(std::memory_order_acquire);if(n>CAP-(h-t)){a.bad=true;return FMOD_OK;}
  size_t first=std::min(n,CAP-size_t(h%CAP));std::memcpy(a.ring.data()+h%CAP,in,first*sizeof(float));if(first<n)std::memcpy(a.ring.data(),in+first,(n-first)*sizeof(float));a.head.store(h+n,std::memory_order_release);return FMOD_OK;
 }
public:
 static AudioTap& instance(){static auto* a=new AudioTap;return *a;}
 void open(const fs::path& file){
  engine=FMODAudioEngine::sharedEngine();if(!engine||!engine->m_system)throw std::runtime_error("FMOD unavailable");auto* sys=engine->m_system;
  int hz=0,channels=0;FMOD_SPEAKERMODE mode=FMOD_SPEAKERMODE_DEFAULT;
  if(sys->getSoftwareFormat(&hz,&mode,&channels)!=FMOD_OK||hz<=0||mode!=FMOD_SPEAKERMODE_STEREO)throw std::runtime_error("FMOD mixer must use stereo output");
  if(sys->getMasterChannelGroup(&master)!=FMOD_OK||!master)throw std::runtime_error("FMOD master unavailable");
  wav.open(file,hz);wavOpen=true;head=0;tail=0;bad=false;
  FMOD_DSP_DESCRIPTION desc{};desc.pluginsdkversion=FMOD_PLUGIN_SDK_VERSION;std::strcpy(desc.name,"Showcase PCM tap");desc.version=1;desc.numinputbuffers=1;desc.numoutputbuffers=1;desc.read=&capture;
  if(sys->createDSP(&desc,&dsp)!=FMOD_OK||!dsp)throw std::runtime_error("FMOD createDSP failed");
  if(master->addDSP(FMOD_CHANNELCONTROL_DSP_TAIL,dsp)!=FMOD_OK)throw std::runtime_error("FMOD addDSP failed");
  music=engine->getBackgroundMusicVolume();sfx=engine->getEffectsVolume();volumeSet=true;engine->setBackgroundMusicVolume(1);engine->setEffectsVolume(1);enabled=true;
 }
 void drain(){if(bad)throw std::runtime_error("Audio overflow or unsupported channel layout");auto t=tail.load(std::memory_order_relaxed),h=head.load(std::memory_order_acquire);auto n=size_t(h-t);size_t first=std::min(n,CAP-size_t(t%CAP));if(first)wav.write(ring.data()+t%CAP,first);if(n>first)wav.write(ring.data(),n-first);tail.store(h,std::memory_order_release);}
 double close(){enabled=false;if(dsp){if(master)master->removeDSP(dsp);dsp->release();dsp=nullptr;}master=nullptr;if(volumeSet&&engine){engine->setBackgroundMusicVolume(music);engine->setEffectsVolume(sfx);}volumeSet=false;engine=nullptr;if(!wavOpen)return 0;wavOpen=false;try{drain();}catch(...){wav.close();throw;}wav.close();return wav.seconds();}
};
enum class State{Idle,ArmVideo,ArmAudio,Video,Audio};
struct Pass {fs::path dir,video,audio;std::string fingerprint;int id=0;double videoSec=0;bool complete=false,lossless=false;int tail=5;};
class Session {
 State state=State::Idle;Config c;Target target;Process encoder;Pass pass;PlayLayer* active=nullptr;bool wasVisible=true,hidden=false,ending=false,readyFrame=false;uint64_t frames=0,endFrame=0;Clock::time_point endTime;
 fs::path makeDir(){auto root=Mod::get()->getSaveDir()/"captures";fs::create_directories(root);auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();for(int i=0;i<1000;++i){auto dir=root/(std::to_string(stamp)+"-"+std::to_string(i));if(fs::create_directory(dir))return dir;}throw std::runtime_error("Cannot create capture directory");}
 void fail(const std::exception& e){log::error("Showcase: {}",e.what());stop(false);}
 int levelId(PlayLayer* p){return p->m_level?p->m_level->m_levelID.value():0;}
 std::string fingerprint(PlayLayer* p){if(!p->m_level)return {};auto* l=p->m_level;return std::to_string(levelId(p))+":"+std::to_string(l->m_levelRev)+":"+std::to_string(std::hash<std::string_view>{}(std::string_view(l->m_levelString.c_str(),l->m_levelString.size())));}
public:
 static Session& get(){static auto* s=new Session;return *s;}
 bool video()const{return state==State::Video;}
 bool audio()const{return state==State::Audio;}
 bool armed()const{return state==State::ArmVideo||state==State::ArmAudio;}
 bool recording()const{return video()||audio();}
 float dt(float orig)const{return video()?1.f/float(c.fps):orig;}
 void arm(bool a){if(recording())stop(false);state=a?State::ArmAudio:State::ArmVideo;log::info("Showcase: {} armed; restart level",a?"audio":"video");}
 void begin(PlayLayer* layer){
  if(recording()){stop(false);return;}if(!armed())return;
  auto a=state==State::ArmAudio;state=a?State::Audio:State::Video;active=layer;ending=readyFrame=false;frames=0;
  try{c=settings();int id=levelId(layer);
   if(!a){pass={};pass.dir=makeDir();pass.id=id;pass.fingerprint=fingerprint(layer);pass.tail=c.tail;pass.lossless=c.codec==Codec::FFV1;pass.video=pass.dir/(pass.lossless?"video.mkv":"video.mp4");target.open(c);encoder.start(exe(),videoArgs(c,pass.video.wstring()),pass.dir/"video.log",true);}
   else{if(!pass.complete||pass.fingerprint!=fingerprint(layer)||pass.id!=id||pass.tail!=c.tail){pass={};pass.dir=makeDir();pass.id=id;pass.fingerprint=fingerprint(layer);pass.tail=c.tail;}pass.audio=pass.dir/"audio.wav";if(fs::exists(pass.audio))throw std::runtime_error("Audio pass already exists; record a new video first");AudioTap::instance().open(pass.audio);}
   log::info("Showcase: capture started, level {}",id);
  }catch(const std::exception& e){fail(e);}
 }
 void afterReset(PlayLayer* layer){if(audio()&&active==layer&&c.hideAudio){wasVisible=layer->isVisible();hidden=true;layer->setVisible(false);}}
 void complete(PlayLayer* layer){if(recording()&&active==layer&&!ending){ending=true;endFrame=frames+uint64_t(c.tail)*c.fps;endTime=Clock::now()+std::chrono::seconds(c.tail);}}
 void afterUpdate(){if(video())readyFrame=true;if(audio()){try{AudioTap::instance().drain();if(ending&&Clock::now()>=endTime)stop(true);}catch(const std::exception& e){fail(e);}}}
 void afterDraw(){if(!video()||!readyFrame)return;readyFrame=false;if(!active||PlayLayer::get()!=active){stop(false);return;}try{encoder.push(target.frame(active,c.hideHud));++frames;if(ending&&frames>=endFrame)stop(true);}catch(const std::exception& e){fail(e);}}
 void stop(bool completed){
  auto old=state;state=State::Idle;readyFrame=false;
  if(hidden&&active)active->setVisible(wasVisible);hidden=false;active=nullptr;
  if(old==State::Video){target.close();try{bool ok=encoder.finish();pass.complete=ok&&completed&&frames>0;pass.videoSec=double(frames)/c.fps;log::info("Showcase: {} frames, {} seconds, complete={}",frames,pass.videoSec,pass.complete);}catch(...){encoder.abort();pass.complete=false;}}
  if(old==State::Audio){try{double sec=AudioTap::instance().close();log::info("Showcase: audio {} seconds, complete={}",sec,completed);if(completed&&pass.complete&&c.autoMerge){if(!matching(pass.videoSec,sec)){log::warn("Showcase: duration mismatch, auto merge refused; use manual alignment");return;}Process mux;auto out=pass.dir/(pass.lossless?"showcase.mkv":"showcase.mp4");mux.start(exe(),mergeArgs(pass.video.wstring(),pass.audio.wstring(),out.wstring(),pass.lossless),pass.dir/"merge.log",false);if(!mux.finish())log::error("Showcase: merge failed; source files preserved");else log::info("Showcase: merged successfully");}}catch(const std::exception& e){log::error("Showcase: audio/merge: {}",e.what());}}
 }
};
}
class $modify(SSPlay,PlayLayer){
 void resetLevel(){auto& s=ss::Session::get();s.begin(this);PlayLayer::resetLevel();s.afterReset(this);}
 void levelComplete(){PlayLayer::levelComplete();ss::Session::get().complete(this);}
 void onQuit(){ss::Session::get().stop(false);PlayLayer::onQuit();}
 void onExit(){ss::Session::get().stop(false);PlayLayer::onExit();}
 void pauseGame(bool unfocused){auto& s=ss::Session::get();if(s.recording())s.stop(false);PlayLayer::pauseGame(unfocused);}
};
class $modify(SSScheduler,CCScheduler){
 void update(float dt){auto& s=ss::Session::get();CCScheduler::update(s.dt(dt));s.afterUpdate();}
};
class $modify(SSDirector,CCDirector){
 void drawScene(){CCDirector::drawScene();ss::Session::get().afterDraw();}
};
class $modify(SSPause,PauseLayer){
 void customSetup(){
  PauseLayer::customSetup();auto* menu=CCMenu::create();auto size=CCDirector::sharedDirector()->getWinSize();menu->setPosition({size.width/2,36});menu->setID("showcase-controls");
  auto add=[&](const char* title,SEL_MenuHandler callback,float x){auto* label=CCLabelBMFont::create(title,"bigFont.fnt");label->setScale(.42f);auto* btn=CCMenuItemSpriteExtra::create(label,this,callback);btn->setPosition({x,0});menu->addChild(btn);};
  add("Arm video",menu_selector(SSPause::onVideo),-100);add("Arm audio",menu_selector(SSPause::onAudio),0);add("Cancel",menu_selector(SSPause::onCancel),100);addChild(menu,100);
 }
 void onVideo(CCObject*){ss::Session::get().arm(false);FLAlertLayer::create("Showcase Studio","Video armed. Restart the level with your Mega Hack macro ready. Presets: Geode mod settings.","OK")->show();}
 void onAudio(CCObject*){ss::Session::get().arm(true);FLAlertLayer::create("Showcase Studio","Audio armed. Disable speedhack and restart the SAME level using the same macro.","OK")->show();}
 void onCancel(CCObject*){ss::Session::get().stop(false);FLAlertLayer::create("Showcase Studio","Capture cancelled. Existing files are retained.","OK")->show();}
};
