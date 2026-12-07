#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/CCDirector.hpp>
#include <Geode/fmod/fmod.hpp>
#include <Windows.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <cstddef>
#include <iomanip>
#include <sstream>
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
 c.tail=int(m->getSettingValue<int64_t>("tail"));c.hideHud=m->getSettingValue<bool>("hide-hud");c.hideAudio=m->getSettingValue<bool>("hide-audio-graphics");c.autoMerge=m->getSettingValue<bool>("auto-merge");c.pbo=m->getSettingValue<bool>("pbo");c.progress=m->getSettingValue<bool>("show-progress");c.supersample=int(m->getSettingValue<int64_t>("supersample"));c.nvencPreset=int(m->getSettingValue<int64_t>("nvenc-preset"));c.bitrate=int(m->getSettingValue<int64_t>("bitrate-mbps"));c.motionSamples=1<<std::clamp(int(m->getSettingValue<int64_t>("motion-samples")),0,4);c.shutter=int(m->getSettingValue<int64_t>("motion-shutter"));c.music=int(m->getSettingValue<int64_t>("music-volume"));c.effects=int(m->getSettingValue<int64_t>("effects-volume"));c.skipPreview=m->getSettingValue<bool>("skip-preview");c.validate();return c;
}
static bool offscreenVisit=false;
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
 std::unique_ptr<gl::API> api;GLuint fbo=0,tex=0,depth=0,resolveFbo=0,resolveTex=0;int w=0,h=0,rw=0,rh=0;
 using BufferData=void(APIENTRY*)(GLenum,std::ptrdiff_t,const void*,GLenum);
 using MapBufferRange=void*(APIENTRY*)(GLenum,std::ptrdiff_t,std::ptrdiff_t,GLbitfield);
 using UnmapBuffer=GLboolean(APIENTRY*)(GLenum);
 using Blit=void(APIENTRY*)(GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLbitfield,GLenum);
 gl::Gen genBuffers=nullptr;gl::Del delBuffers=nullptr;BufferData bufferData=nullptr;MapBufferRange mapBuffer=nullptr;UnmapBuffer unmapBuffer=nullptr;Blit blit=nullptr;
 std::array<GLuint,3> buffers{};size_t head=0,pending=0;bool async=false;
 TemporalAccumulator temporal;std::vector<unsigned char> temporalFrame;int samples=1;
 size_t bytes()const{return size_t(w)*h*4;}
 void colorTexture(GLuint& t,int width,int height){
  glGenTextures(1,&t);glBindTexture(GL_TEXTURE_2D,t);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
  glTexImage2D(GL_TEXTURE_2D,0,gl::RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);api->attachT(gl::FRAMEBUFFER,gl::COLOR_ATTACHMENT0,GL_TEXTURE_2D,t,0);
 }
 void collect(Process& encoder){
  if(!pending)return;
  auto pixels=encoder.acquire(bytes());GLint saved=0;glGetIntegerv(gl::PACK_BUFFER_BINDING,&saved);
  api->bindBuffer(gl::PACK_BUFFER,buffers[head]);
  auto* p=mapBuffer(gl::PACK_BUFFER,0,std::ptrdiff_t(bytes()),0x0001);
  if(!p){api->bindBuffer(gl::PACK_BUFFER,saved);throw std::runtime_error("PBO mapping failed; use Compatibility mode");}
  std::memcpy(pixels.data(),p,bytes());auto ok=unmapBuffer(gl::PACK_BUFFER);api->bindBuffer(gl::PACK_BUFFER,saved);
  if(!ok)throw std::runtime_error("PBO data invalid; use Compatibility mode");
  head=(head+1)%buffers.size();--pending;encoder.push(std::move(pixels));
 }
public:
 bool asynchronous()const{return async;}
 size_t pendingFrames()const{return pending;}
 void close(){
  if(api){if(delBuffers&&buffers[0])delBuffers(GLsizei(buffers.size()),buffers.data());if(depth)api->delR(1,&depth);if(fbo)api->delF(1,&fbo);if(resolveFbo)api->delF(1,&resolveFbo);if(tex)glDeleteTextures(1,&tex);if(resolveTex)glDeleteTextures(1,&resolveTex);}
  buffers={};head=pending=0;async=false;temporal=TemporalAccumulator{};std::vector<unsigned char>().swap(temporalFrame);samples=1;depth=fbo=tex=resolveFbo=resolveTex=0;api.reset();
 }
 void open(Config c){
  close();samples=c.samples();api=std::make_unique<gl::API>();w=c.width;h=c.height;rw=c.renderWidth();rh=c.renderHeight();GLint max=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&max);GLint maxR=0;glGetIntegerv(0x84E8,&maxR);
  if(rw>max||rh>max||rw>maxR||rh>maxR)throw std::runtime_error("Supersampling exceeds GPU texture or renderbuffer limit");
  if(rw!=w||rh!=h)blit=gl::load<Blit>("glBlitFramebuffer");
  GLint draw=0,read=0,oldTex=0,oldR=0,oldPack=0;glGetIntegerv(gl::FRAMEBUFFER_BINDING,&draw);glGetIntegerv(gl::READ_BINDING,&read);glGetIntegerv(GL_TEXTURE_BINDING_2D,&oldTex);glGetIntegerv(gl::RENDERBUFFER_BINDING,&oldR);glGetIntegerv(gl::PACK_BUFFER_BINDING,&oldPack);
  // Clear stale errors before checking allocation; always restore bindings below.
  for(int i=0;i<16&&glGetError()!=GL_NO_ERROR;++i){}
  api->genF(1,&fbo);api->bindF(gl::FRAMEBUFFER,fbo);colorTexture(tex,rw,rh);
  api->genR(1,&depth);api->bindR(gl::RENDERBUFFER,depth);api->storageR(gl::RENDERBUFFER,gl::DEPTH24_STENCIL8,rw,rh);api->attachR(gl::FRAMEBUFFER,gl::DEPTH_STENCIL_ATTACHMENT,gl::RENDERBUFFER,depth);
  auto status=api->check(gl::FRAMEBUFFER);
  if(status==gl::COMPLETE&&(rw!=w||rh!=h)){api->genF(1,&resolveFbo);api->bindF(gl::FRAMEBUFFER,resolveFbo);colorTexture(resolveTex,w,h);status=api->check(gl::FRAMEBUFFER);}
  auto allocError=glGetError();
  if(status==gl::COMPLETE&&allocError==GL_NO_ERROR&&c.pbo&&samples==1){
   try{
    genBuffers=gl::load<gl::Gen>("glGenBuffers");delBuffers=gl::load<gl::Del>("glDeleteBuffers");bufferData=gl::load<BufferData>("glBufferData");mapBuffer=gl::load<MapBufferRange>("glMapBufferRange");unmapBuffer=gl::load<UnmapBuffer>("glUnmapBuffer");
    genBuffers(GLsizei(buffers.size()),buffers.data());
    for(auto b:buffers){if(!b)throw std::runtime_error("PBO allocation failed");api->bindBuffer(gl::PACK_BUFFER,b);bufferData(gl::PACK_BUFFER,std::ptrdiff_t(bytes()),nullptr,0x88E1);}
    if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("PBO allocation failed");async=true;
   }catch(const std::exception& e){if(delBuffers&&buffers[0])delBuffers(GLsizei(buffers.size()),buffers.data());buffers={};async=false;for(int i=0;i<16&&glGetError()!=GL_NO_ERROR;++i){}log::warn("Showcase: PBO unavailable, using Compatibility: {}",e.what());}
  }
  api->bindBuffer(gl::PACK_BUFFER,oldPack);api->bindF(gl::DRAW_FRAMEBUFFER,draw);api->bindF(gl::READ_FRAMEBUFFER,read);api->bindR(gl::RENDERBUFFER,oldR);glBindTexture(GL_TEXTURE_2D,oldTex);
  if(status!=gl::COMPLETE||allocError!=GL_NO_ERROR){close();throw std::runtime_error("Offscreen framebuffer allocation failed; lower supersampling or resolution");}
 }
 void frame(PlayLayer* layer,bool hideHud,Process& encoder,bool lastSample=true){
  if(async&&pending==buffers.size())collect(encoder);
  std::vector<unsigned char> pixels;if(!async){if(samples>1){pixels.swap(temporalFrame);if(pixels.empty())pixels=encoder.acquire(bytes());else pixels.resize(bytes());}else pixels=encoder.acquire(bytes());}
  GLint draw=0,read=0,vp[4]{},pack=0,packBuffer=0,rowLength=0,skipRows=0,skipPixels=0;GLfloat clear[4]{};GLboolean color[4]{},depthMask{};auto scissor=glIsEnabled(GL_SCISSOR_TEST);glGetIntegerv(gl::FRAMEBUFFER_BINDING,&draw);glGetIntegerv(gl::READ_BINDING,&read);glGetIntegerv(GL_VIEWPORT,vp);glGetIntegerv(GL_PACK_ALIGNMENT,&pack);glGetIntegerv(gl::PACK_BUFFER_BINDING,&packBuffer);glGetIntegerv(GL_PACK_ROW_LENGTH,&rowLength);glGetIntegerv(GL_PACK_SKIP_ROWS,&skipRows);glGetIntegerv(GL_PACK_SKIP_PIXELS,&skipPixels);glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);glGetBooleanv(GL_COLOR_WRITEMASK,color);glGetBooleanv(GL_DEPTH_WRITEMASK,&depthMask);
  api->bindF(gl::FRAMEBUFFER,fbo);glViewport(0,0,rw,rh);glDisable(GL_SCISSOR_TEST);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glDepthMask(GL_TRUE);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT|GL_STENCIL_BUFFER_BIT);
  auto* hud=layer->m_uiLayer;bool wasVisible=hud&&hud->isVisible();if(hideHud&&hud)hud->setVisible(false);
  {struct Guard{Guard(){offscreenVisit=true;}~Guard(){offscreenVisit=false;}} guard;layer->visit();}if(hideHud&&hud)hud->setVisible(wasVisible);
  api->bindF(gl::READ_FRAMEBUFFER,fbo);
  if(resolveFbo){glDisable(GL_SCISSOR_TEST);api->bindF(gl::DRAW_FRAMEBUFFER,resolveFbo);blit(0,0,rw,rh,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_LINEAR);api->bindF(gl::READ_FRAMEBUFFER,resolveFbo);}
  api->bindBuffer(gl::PACK_BUFFER,async?buffers[(head+pending)%buffers.size()]:0);glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_PACK_ROW_LENGTH,0);glPixelStorei(GL_PACK_SKIP_ROWS,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);
  glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,async?nullptr:pixels.data());auto err=glGetError();
  api->bindBuffer(gl::PACK_BUFFER,packBuffer);glPixelStorei(GL_PACK_ALIGNMENT,pack);glPixelStorei(GL_PACK_ROW_LENGTH,rowLength);glPixelStorei(GL_PACK_SKIP_ROWS,skipRows);glPixelStorei(GL_PACK_SKIP_PIXELS,skipPixels);api->bindF(gl::DRAW_FRAMEBUFFER,draw);api->bindF(gl::READ_FRAMEBUFFER,read);glViewport(vp[0],vp[1],vp[2],vp[3]);if(scissor)glEnable(GL_SCISSOR_TEST);else glDisable(GL_SCISSOR_TEST);glColorMask(color[0],color[1],color[2],color[3]);glDepthMask(depthMask);glClearColor(clear[0],clear[1],clear[2],clear[3]);
  if(err!=GL_NO_ERROR)throw std::runtime_error("OpenGL error during capture: "+std::to_string(err));
  if(async)++pending;else if(samples>1){temporal.add(pixels);if(lastSample){temporal.finish(pixels);encoder.push(std::move(pixels));}else temporalFrame.swap(pixels);}else encoder.push(std::move(pixels));
 }
 void flush(Process& encoder){while(pending)collect(encoder);}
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
 void open(const fs::path& file,int musicPercent,int effectsPercent){
  engine=FMODAudioEngine::sharedEngine();if(!engine||!engine->m_system)throw std::runtime_error("FMOD unavailable");auto* sys=engine->m_system;
  int hz=0,channels=0;FMOD_SPEAKERMODE mode=FMOD_SPEAKERMODE_DEFAULT;
  if(sys->getSoftwareFormat(&hz,&mode,&channels)!=FMOD_OK||hz<=0||mode!=FMOD_SPEAKERMODE_STEREO)throw std::runtime_error("FMOD mixer must use stereo output");
  if(sys->getMasterChannelGroup(&master)!=FMOD_OK||!master)throw std::runtime_error("FMOD master unavailable");
  wav.open(file,hz);wavOpen=true;head=0;tail=0;bad=false;
  FMOD_DSP_DESCRIPTION desc{};desc.pluginsdkversion=FMOD_PLUGIN_SDK_VERSION;std::strcpy(desc.name,"Showcase PCM tap");desc.version=1;desc.numinputbuffers=1;desc.numoutputbuffers=1;desc.read=&capture;
  if(sys->createDSP(&desc,&dsp)!=FMOD_OK||!dsp)throw std::runtime_error("FMOD createDSP failed");
  if(master->addDSP(FMOD_CHANNELCONTROL_DSP_TAIL,dsp)!=FMOD_OK)throw std::runtime_error("FMOD addDSP failed");
  music=engine->getBackgroundMusicVolume();sfx=engine->getEffectsVolume();volumeSet=true;engine->setBackgroundMusicVolume(float(musicPercent)/100.f);engine->setEffectsVolume(float(effectsPercent)/100.f);enabled=true;
 }
 void drain(){if(bad)throw std::runtime_error("Audio overflow or unsupported channel layout");auto t=tail.load(std::memory_order_relaxed),h=head.load(std::memory_order_acquire);auto n=size_t(h-t);size_t first=std::min(n,CAP-size_t(t%CAP));if(first)wav.write(ring.data()+t%CAP,first);if(n>first)wav.write(ring.data(),n-first);tail.store(h,std::memory_order_release);}
 double close(){enabled=false;if(dsp){if(master)master->removeDSP(dsp);dsp->release();dsp=nullptr;}master=nullptr;if(volumeSet&&engine){engine->setBackgroundMusicVolume(music);engine->setEffectsVolume(sfx);}volumeSet=false;engine=nullptr;if(!wavOpen)return 0;wavOpen=false;try{drain();}catch(...){wav.close();throw;}wav.close();return wav.seconds();}
};
enum class State{Idle,ArmVideo,ArmAudio,Video,Audio};
struct Pass {fs::path dir,video,audio;std::string fingerprint;int id=0;double videoSec=0;bool complete=false,lossless=false,audioComplete=false;int tail=5;double audioSec=0;std::wstring name=L"level-untitled";};
class Session {
 State state=State::Idle;Config c;Target target;Process encoder;Pass pass;PlayLayer* active=nullptr;bool wasVisible=true,hidden=false,ending=false,readyFrame=false;uint64_t frames=0,endFrame=0;int sampleIndex=0;Clock::time_point endTime,started,lastStatus;
 CCLabelBMFont* status=nullptr;uint64_t lastFrames=0;
 void clearStatus(){if(status){status->removeFromParent();status->release();status=nullptr;}}
 void report(){
  if(!c.progress||!active)return;auto now=Clock::now();if(now-lastStatus<std::chrono::milliseconds(500))return;
  double elapsed=std::chrono::duration<double>(now-started).count();double rate=double(frames-lastFrames)/std::chrono::duration<double>(now-lastStatus).count();lastFrames=frames;lastStatus=now;
  auto* director=CCDirector::sharedDirector();auto* scene=director->getRunningScene();if(!scene)return;
  if(!status){status=CCLabelBMFont::create("","bigFont.fnt");status->retain();status->setScale(.36f);status->setAnchorPoint({0,1});auto size=director->getWinSize();status->setPosition({5,size.height-5});scene->addChild(status,10000);}
  std::ostringstream line;line<<std::fixed<<std::setprecision(1);
  line<<(video()?(target.asynchronous()?"PBO":"COMPAT"):"AUDIO")<<" | "<<std::clamp(active->getCurrentPercent(),0.f,100.f)<<"% | "<<elapsed<<"s";
  if(video())line<<" | "<<rate<<" FPS | "<<frames<<" frames"<<(c.samples()>1?" | MB":"");status->setString(line.str().c_str());
 }
 std::wstring nameFor(PlayLayer* layer){try{if(layer&&layer->m_level)return safeLevelName(fs::u8path(layer->m_level->m_levelName.c_str()).wstring());}catch(...){}return L"level-untitled";}
 fs::path makeDir(PlayLayer* layer){auto root=Mod::get()->getSaveDir()/"captures";auto custom=Mod::get()->getSettingValue<std::string>("output-dir");if(!custom.empty()){auto requested=fs::u8path(custom);root=requested.is_absolute()?requested:Mod::get()->getSaveDir()/requested;}fs::create_directories(root);auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();for(int i=0;i<1000;++i){auto dir=root/(nameFor(layer)+L"-"+std::to_wstring(stamp)+L"-"+std::to_wstring(i));if(fs::create_directory(dir))return dir;}throw std::runtime_error("Cannot create capture directory");}
 void fail(const std::exception& e){log::error("Showcase: {}",e.what());stop(false);}
 int levelId(PlayLayer* p){return p->m_level?p->m_level->m_levelID.value():0;}
 std::string fingerprint(PlayLayer* p){if(!p->m_level)return {};auto* l=p->m_level;return std::to_string(levelId(p))+":"+std::to_string(l->m_levelRev)+":"+std::to_string(std::hash<std::string_view>{}(std::string_view(l->m_levelString.c_str(),l->m_levelString.size())));}
public:
 static Session& get(){static auto* s=new Session;return *s;}
 bool video()const{return state==State::Video;}
 bool audio()const{return state==State::Audio;}
 bool armed()const{return state==State::ArmVideo||state==State::ArmAudio;}
 bool recording()const{return video()||audio();}
 float dt(float orig)const{return video()?1.f/float(c.fps*c.samples()):orig;}
 bool skipPreview(GJBaseGameLayer* layer)const{return video()&&c.skipPreview&&active==layer&&!offscreenVisit;}
 void arm(bool a){if(recording())stop(false);state=a?State::ArmAudio:State::ArmVideo;log::info("Showcase: {} armed; restart level",a?"audio":"video");}
 void begin(PlayLayer* layer){
  if(recording()){stop(false);return;}if(!armed())return;
  auto a=state==State::ArmAudio;state=a?State::Audio:State::Video;active=layer;ending=readyFrame=false;frames=lastFrames=0;sampleIndex=0;started=lastStatus=Clock::now();
  try{c=settings();int id=levelId(layer);
   if(!a){pass={};pass.dir=makeDir(layer);pass.name=nameFor(layer);pass.id=id;pass.fingerprint=fingerprint(layer);pass.tail=c.tail;pass.lossless=c.codec==Codec::FFV1;pass.video=pass.dir/(pass.lossless?"video.mkv":"video.mp4");target.open(c);encoder.start(exe(),videoArgs(c,pass.video.wstring()),pass.dir/"video.log",true);}
   else{if(!pass.complete||pass.fingerprint!=fingerprint(layer)||pass.id!=id||pass.tail!=c.tail){pass={};pass.dir=makeDir(layer);pass.name=nameFor(layer);pass.id=id;pass.fingerprint=fingerprint(layer);pass.tail=c.tail;}pass.audio=pass.dir/"audio.wav";for(int i=1;fs::exists(pass.audio);++i){if(i>999)throw std::runtime_error("Too many audio retries");pass.audio=pass.dir/("audio-"+std::to_string(i)+".wav");}pass.audioComplete=false;AudioTap::instance().open(pass.audio,c.music,c.effects);}
   log::info("Showcase: capture started, level {}",id);
  }catch(const std::exception& e){fail(e);}
 }
 void afterReset(PlayLayer* layer){if(audio()&&active==layer&&c.hideAudio){wasVisible=layer->isVisible();hidden=true;layer->setVisible(false);}}
 void complete(PlayLayer* layer){if(recording()&&active==layer&&!ending){ending=true;endFrame=frames+uint64_t(c.tail)*c.fps;endTime=Clock::now()+std::chrono::seconds(c.tail);}}
 void afterUpdate(){if(video())readyFrame=true;if(audio()){try{AudioTap::instance().drain();if(ending&&Clock::now()>=endTime)stop(true);else report();}catch(const std::exception& e){fail(e);}}}
 void afterDraw(){if(!video()||!readyFrame)return;readyFrame=false;if(!active||PlayLayer::get()!=active){stop(false);return;}try{++sampleIndex;bool last=sampleIndex==c.samples();if(sampleIndex>c.samples()-c.exposureSamples())target.frame(active,c.hideHud,encoder,last);if(last){sampleIndex=0;++frames;if(ending&&frames>=endFrame){stop(true);return;}}report();}catch(const std::exception& e){fail(e);}}
 std::string mergeLast(bool manual){
  if(recording())return "Finish the current capture first.";
  try{
   if(!pass.complete||!pass.audioComplete||!fs::is_regular_file(pass.video)||!fs::is_regular_file(pass.audio))return "No completed matching video and audio pair in this session.";
   if(!manual&&!matching(pass.videoSec,pass.audioSec))return "Duration mismatch. Use Merge last to manually align the tracks.";
   double offset=manual?double(Mod::get()->getSettingValue<int64_t>("audio-offset-ms"))/1000.:0.;
   auto ext=pass.lossless?L".mkv":L".mp4";auto name=pass.name;
   if(manual){auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();name+=L"-manual-"+std::to_wstring(stamp);}
   auto out=pass.dir/(name+ext);Process mux;mux.start(exe(),mergeArgs(pass.video.wstring(),pass.audio.wstring(),out.wstring(),pass.lossless,offset),pass.dir/"merge.log",false);
   if(!mux.finish())return "FFmpeg merge failed. Source files retained; inspect merge.log.";
   log::info("Showcase: merged successfully");return {};
  }catch(const std::exception& e){return e.what();}
 }
 void showHistory(){
  std::string info;auto* m=Mod::get();
  for(int i=0;i<5;++i){auto item=m->getSavedValue<std::string>("history-"+std::to_string(i),"");if(!item.empty())info+=item+"\n";}
  if(info.empty())info="No completed video captures yet.";
  FLAlertLayer::create("Recent captures",info.c_str(),"OK")->show();
 }
 void recordHistory(){
  auto* m=Mod::get();
  std::ostringstream line;line<<std::fixed<<std::setprecision(1);
  auto name=pass.name;std::string ascii;for(wchar_t ch:name)ascii+=ch>=32&&ch<127?char(ch):'?';
  auto elapsed=std::chrono::duration<double>(Clock::now()-started).count();
  line<<ascii<<" | "<<c.width<<"x"<<c.height<<" "<<c.fps<<"fps | "<<double(frames)/std::max(.001,elapsed)<<" render fps";
  auto item=line.str();
  for(int i=4;i>0;--i)m->setSavedValue<std::string>("history-"+std::to_string(i),m->getSavedValue<std::string>("history-"+std::to_string(i-1),""));
  m->setSavedValue<std::string>("history-0",item);
  auto result=m->saveData();if(result.isErr())log::warn("Showcase: history save failed");
  log::info("Showcase: benchmark {}",item);
 }
 void stop(bool completed){
  auto old=state;state=State::Idle;readyFrame=false;clearStatus();
  if(hidden&&active)active->setVisible(wasVisible);hidden=false;active=nullptr;
  if(old==State::Video){try{if(completed)target.flush(encoder);else frames-=std::min<uint64_t>(frames,target.pendingFrames());target.close();bool ok=encoder.finish();pass.complete=ok&&completed&&frames>0;pass.videoSec=double(frames)/c.fps;log::info("Showcase: {} frames, {} seconds, complete={}",frames,pass.videoSec,pass.complete);if(pass.complete){try{recordHistory();}catch(const std::exception& e){log::warn("Showcase: history: {}",e.what());}if(Mod::get()->getSettingValue<bool>("auto-arm-audio")){state=State::ArmAudio;log::info("Showcase: audio armed; restart the same macro at normal speed");}}}catch(const std::exception& e){target.close();encoder.abort();pass.complete=false;log::error("Showcase: finalizing video: {}",e.what());}}
  if(old==State::Audio){try{double sec=AudioTap::instance().close();pass.audioSec=sec;pass.audioComplete=completed&&sec>0;log::info("Showcase: audio {} seconds, complete={}",sec,completed);if(completed&&pass.complete&&c.autoMerge){auto error=mergeLast(false);if(!error.empty())log::warn("Showcase: {}",error);}}catch(const std::exception& e){pass.audioComplete=false;log::error("Showcase: audio/merge: {}",e.what());}}
 }
};
}

namespace ss {
class StudioPopup : public geode::Popup {
 static inline StudioPopup* current=nullptr;
 std::array<geode::TextInput*,5> inputs{};
 CCLabelBMFont* codecLabel=nullptr;
 CCLabelBMFont* optionsLabel=nullptr;
 CCLabelBMFont* modeLabel=nullptr;CCLabelBMFont* ssaaLabel=nullptr;CCLabelBMFont* nvencLabel=nullptr;CCLabelBMFont* slotLabel=nullptr;
 bool pbo=false,progress=true;int supersample=0,nvencPreset=6,slot=1;
 Config advanced;CCLabelBMFont* motionLabel=nullptr;
 Codec codec=Codec::Hevc;
 bool hud=false,hideAudio=true,merge=true;
 void label(const char* title,float x,float y,float scale=.38f){
  auto* node=CCLabelBMFont::create(title,"bigFont.fnt");
  node->setScale(scale);node->setPosition({x,y});m_mainLayer->addChild(node,2);
 }
 CCLabelBMFont* button(const char* title,int tag,float x,float y,float scale=.43f){
  auto* node=CCLabelBMFont::create(title,"goldFont.fnt");node->setScale(scale);
  auto* item=CCMenuItemSpriteExtra::create(node,this,menu_selector(StudioPopup::clicked));
  item->setTag(tag);item->setPosition({x,y});m_buttonMenu->addChild(item);return node;
 }
 void refresh(){
  static constexpr const char* names[]={"HEVC NVENC","H.264 NVENC","Software H.264","FFV1 lossless","HEVC NVENC 10-bit"};
  codecLabel->setString(names[int(codec)]);
  auto info=std::string("HUD: ")+(hud?"hidden":"visible")+"   Audio graphics: "+(hideAudio?"off":"on")+"   Merge: "+(merge?"on":"off");
  optionsLabel->setString(info.c_str());
  modeLabel->setString(pbo?"Performance":"Compatibility");
  static const char* aa[]={"SSAA 1x","SSAA 1.5x","SSAA 2x"};ssaaLabel->setString(aa[supersample]);
  nvencLabel->setString(("NVENC P"+std::to_string(nvencPreset)).c_str());auto name=Mod::get()->getSettingValue<std::string>("preset-name-"+std::to_string(slot));if(name.empty())name="Slot "+std::to_string(slot);slotLabel->setString(name.c_str());slotLabel->limitLabelWidth(78,.36f,.18f);motionLabel->setString(advanced.samples()==1?"MB off":("MB "+std::to_string(advanced.samples())+"x").c_str());
 }
 void load(Config c){
  int values[]={c.width,c.height,c.fps,c.quality,c.tail};
  for(size_t i=0;i<inputs.size();++i)inputs[i]->setString(std::to_string(values[i]).c_str());
  advanced=c;codec=c.codec;hud=c.hideHud;hideAudio=c.hideAudio;merge=c.autoMerge;pbo=c.pbo;progress=c.progress;supersample=c.supersample;nvencPreset=c.nvencPreset;refresh();
 }
 Config read(){
   int v[5]{};
   for(size_t i=0;i<inputs.size();++i){
    std::string raw=inputs[i]->getString().c_str();size_t used=0;v[i]=std::stoi(raw,&used);if(used!=raw.size())throw std::runtime_error("Invalid number");
   }
   Config c=advanced;c.width=v[0];c.height=v[1];c.fps=v[2];c.quality=v[3];c.tail=v[4];c.codec=codec;c.hideHud=hud;c.hideAudio=hideAudio;c.autoMerge=merge;c.pbo=pbo;c.progress=progress;c.supersample=supersample;c.nvencPreset=nvencPreset;c.validate();return c;
 }
 bool apply(){
  if(Session::get().recording())return false;
  try{auto c=read();auto* m=Mod::get();
   m->setSettingValue<int64_t>("width",c.width);m->setSettingValue<int64_t>("height",c.height);m->setSettingValue<int64_t>("fps",c.fps);m->setSettingValue<int64_t>("quality",c.quality);m->setSettingValue<int64_t>("tail",c.tail);m->setSettingValue<int64_t>("encoder",int(c.codec));
   m->setSettingValue<bool>("hide-hud",c.hideHud);m->setSettingValue<bool>("hide-audio-graphics",c.hideAudio);m->setSettingValue<bool>("auto-merge",c.autoMerge);
   m->setSettingValue<bool>("pbo",c.pbo);m->setSettingValue<bool>("show-progress",c.progress);m->setSettingValue<int64_t>("supersample",c.supersample);m->setSettingValue<int64_t>("nvenc-preset",c.nvencPreset);
   m->setSettingValue<int64_t>("bitrate-mbps",c.bitrate);m->setSettingValue<int64_t>("motion-samples",c.motionSamples==16?4:c.motionSamples==8?3:c.motionSamples==4?2:c.motionSamples==2?1:0);m->setSettingValue<int64_t>("motion-shutter",c.shutter);m->setSettingValue<int64_t>("music-volume",c.music);m->setSettingValue<int64_t>("effects-volume",c.effects);m->setSettingValue<bool>("skip-preview",c.skipPreview);
   m->setSettingValue<int64_t>("preset",3);
   auto saved=m->saveData();if(saved.isErr())log::warn("Showcase: could not persist settings");
   log::info("Showcase: applied {}x{} at {} FPS",c.width,c.height,c.fps);return true;
  }catch(const std::exception&){
   FLAlertLayer::create("Invalid settings","Use even dimensions: 640-7680 x 360-4320. FPS 30-240, quality 0-35, tail 0-10.","OK")->show();return false;
  }
 }
 void clicked(CCObject* sender){
  int tag=static_cast<CCNode*>(sender)->getTag();
  if(tag>=0&&tag<=2){
   auto c=preset(tag);c.hideHud=hud;c.hideAudio=hideAudio;c.autoMerge=merge;c.pbo=pbo;c.progress=progress;c.supersample=supersample;c.nvencPreset=nvencPreset;c.bitrate=advanced.bitrate;c.motionSamples=advanced.motionSamples;c.shutter=advanced.shutter;c.music=advanced.music;c.effects=advanced.effects;c.skipPreview=advanced.skipPreview;
   try{c.tail=std::stoi(inputs[4]->getString().c_str());}catch(...){}
   load(c);return;
  }
  if(tag==3){codec=Codec((int(codec)+1)%5);refresh();return;}
  if(tag==4){hud=!hud;refresh();return;}
  if(tag==5){hideAudio=!hideAudio;refresh();return;}
  if(tag==6){merge=!merge;refresh();return;}
  if(tag==7){if(apply())FLAlertLayer::create("Showcase Studio","Settings applied. They will be used for the next capture, without restarting the game.","OK")->show();return;}
  if(tag==8||tag==9){
   if(!PlayLayer::get()){FLAlertLayer::create("Showcase Studio","Open a level first.","OK")->show();return;}
   if(!apply())return;
   Session::get().arm(tag==9);onClose(nullptr);
   FLAlertLayer::create("Showcase Studio",tag==8?"Video armed. Restart the level with your macro ready.":"Audio armed. Disable speedhack and restart the same level.","OK")->show();return;
  }
  if(tag==10){Session::get().stop(false);onClose(nullptr);return;}
  if(tag==11){onClose(nullptr);geode::openKeybindsPopup(geode::KeybindCategory::Universal,Mod::get());return;}
  if(tag==12){if(apply()){onClose(nullptr);geode::openSettingsPopup(Mod::get());}return;}
  if(tag==13){pbo=!pbo;refresh();return;}
  if(tag==14){supersample=(supersample+1)%3;refresh();return;}
  if(tag==15){nvencPreset=nvencPreset%7+1;refresh();return;}
  if(tag==16){slot=slot%3+1;refresh();return;}
  if(tag==17){try{auto* m=Mod::get();m->setSavedValue<std::string>("user-preset-"+std::to_string(slot),serializePreset(read()));auto saved=m->saveData();if(saved.isErr())throw std::runtime_error("Could not save preset to disk");FLAlertLayer::create("Preset","Saved to selected slot.","OK")->show();}catch(const std::exception& e){FLAlertLayer::create("Preset",e.what(),"OK")->show();}return;}
  if(tag==18){try{auto value=Mod::get()->getSavedValue<std::string>("user-preset-"+std::to_string(slot),"");if(value.empty())throw std::runtime_error("This preset slot is empty.");load(deserializePreset(value));}catch(const std::exception& e){FLAlertLayer::create("Preset",e.what(),"OK")->show();}return;}
  if(tag==20){advanced.motionSamples=advanced.motionSamples==16?1:advanced.motionSamples*2;if(advanced.shutter==0)advanced.shutter=100;refresh();return;}
  if(tag==21){Session::get().showHistory();return;}
  if(tag==19){geode::createQuickPopup("Manual merge","Merge the last completed pair, even if durations differ? The audio offset in Advanced is applied. Originals are retained.","Cancel","Merge",[](FLAlertLayer*,bool yes){if(!yes)return;auto error=Session::get().mergeLast(true);FLAlertLayer::create("Showcase Studio",error.empty()?"Merged successfully.":error.c_str(),"OK")->show();});return;}
 }
 bool init(){
  if(!geode::Popup::init(370.f,310.f))return false;
  // The Popup menu is centered on its parent by the SDK; set its origin explicitly.
  m_buttonMenu->setPosition({0,0});m_buttonMenu->setAnchorPoint({0,0});m_buttonMenu->ignoreAnchorPointForPosition(false);
  setTitle("Showcase Studio");
  button("1080p60",0,70,262);button("4K60",1,185,262);button("4K120",2,300,262);
  const char* names[]={"Width","Height","FPS","CQ / CRF","Tail (sec)"};
  for(size_t i=0;i<inputs.size();++i){
   float x=42.f+71.5f*float(i);
   label(names[i],x,235,.31f);
   auto* field=geode::TextInput::create(63.f,names[i]);field->setCommonFilter(geode::CommonFilter::Uint);field->setMaxCharCount(5);field->setScale(.86f);field->setPosition({x,213});m_mainLayer->addChild(field,3);inputs[i]=field;
  }
  label("Encoder:",60,183);codecLabel=CCLabelBMFont::create("","bigFont.fnt");codecLabel->setScale(.38f);codecLabel->setPosition({184,183});m_mainLayer->addChild(codecLabel,2);button("Change",3,307,183);
  optionsLabel=CCLabelBMFont::create("","bigFont.fnt");optionsLabel->setScale(.30f);optionsLabel->setPosition({185,155});m_mainLayer->addChild(optionsLabel,2);
  button("Toggle HUD",4,66,135,.36f);button("Audio graphics",5,185,135,.36f);button("Auto merge",6,303,135,.36f);
  modeLabel=button("Compatibility",13,70,111,.34f);ssaaLabel=button("SSAA 1x",14,190,111,.34f);nvencLabel=button("NVENC P6",15,306,111,.34f);
  button("Apply",7,55,84);button("Arm video",8,143,84);button("Arm audio",9,235,84);button("Cancel",10,323,84);
  button("Keybinds",11,48,56,.36f);button("Advanced",12,137,56,.36f);motionLabel=button("MB off",20,228,56,.36f);button("History",21,321,56,.36f);
  slotLabel=button("Slot 1",16,50,27,.36f);button("Save preset",17,140,27,.36f);button("Load preset",18,233,27,.36f);button("Merge last",19,325,27,.36f);
  try{load(settings());}catch(...){load(preset(2));}
  return true;
 }
 ~StudioPopup() override{if(current==this)current=nullptr;}
public:
 static void open(){
  if(current||Session::get().recording())return;
  auto* p=new StudioPopup;
  if(p->init()){p->autorelease();current=p;p->show();}else delete p;
 }
};
}
$on_mod(Loaded) {
 geode::listenForKeybindSettingPresses("open-menu",[](geode::Keybind const&,bool down,bool repeat,double){
  if(down&&!repeat)ss::StudioPopup::open();
 });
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
class $modify(SSBase,GJBaseGameLayer){
 void visit(){if(!ss::Session::get().skipPreview(this))GJBaseGameLayer::visit();}
};
class $modify(SSDirector,CCDirector){
 void drawScene(){CCDirector::drawScene();ss::Session::get().afterDraw();}
};
class $modify(SSPause,PauseLayer){
 void customSetup(){
  PauseLayer::customSetup();auto* menu=CCMenu::create();auto size=CCDirector::sharedDirector()->getWinSize();menu->setPosition({size.width/2,36});menu->setID("showcase-controls");
  auto add=[&](const char* title,SEL_MenuHandler callback,float x){auto* label=CCLabelBMFont::create(title,"bigFont.fnt");label->setScale(.42f);auto* btn=CCMenuItemSpriteExtra::create(label,this,callback);btn->setPosition({x,0});menu->addChild(btn);};
  add("Showcase Studio",menu_selector(SSPause::onStudio),0);addChild(menu,100);
 }
 void onStudio(CCObject*){ss::StudioPopup::open();}
 void onVideo(CCObject*){ss::Session::get().arm(false);FLAlertLayer::create("Showcase Studio","Video armed. Restart the level with your Mega Hack macro ready. Presets: Geode mod settings.","OK")->show();}
 void onAudio(CCObject*){ss::Session::get().arm(true);FLAlertLayer::create("Showcase Studio","Audio armed. Disable speedhack and restart the SAME level using the same macro.","OK")->show();}
 void onCancel(CCObject*){ss::Session::get().stop(false);FLAlertLayer::create("Showcase Studio","Capture cancelled. Existing files are retained.","OK")->show();}
};
