#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/cocos.hpp>
#if SHOWCASE_GEODE6
#include <asp/fs/std.hpp>
#endif
#include <fstream>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/CCRenderTexture.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/CCDirector.hpp>
#include <Geode/fmod/fmod.hpp>
#include <Windows.h>
#include <psapi.h>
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
// Keep the recorder's Windows filesystem implementation shared between SDKs.
static fs::path saveDir(){
#if SHOWCASE_GEODE6
 auto path = Mod::get()->getSaveDir().toStdPath();
 if (path.isErr()) throw std::runtime_error("Cannot convert Geode save directory to a Windows path");
 return std::move(path).unwrap();
#else
 return Mod::get()->getSaveDir();
#endif
}
static bool openFolder(const fs::path& path){
#if SHOWCASE_GEODE6
 return geode::utils::file::openFolder(asp::fs::Path::fromStdPath(path));
#else
 return geode::utils::file::openFolder(path);
#endif
}
static void unfocus(geode::TextInput* input){
#if SHOWCASE_GEODE6
 input->unfocus();
#else
 input->defocus();
#endif
}
struct MemorySample {uint64_t working=0,privateBytes=0;bool valid=false;};
static MemorySample memorySample(){
 PROCESS_MEMORY_COUNTERS_EX counters{};counters.cb=sizeof(counters);
 if(!K32GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),sizeof(counters)))return {};
 return {uint64_t(counters.WorkingSetSize),uint64_t(counters.PrivateUsage),true};
}
static Config settings(){
 auto* m=Mod::get();int p=int(m->getSettingValue<int64_t>("preset"));auto c=preset(p);
 if(p==3){c.width=int(m->getSettingValue<int64_t>("width"));c.height=int(m->getSettingValue<int64_t>("height"));c.fps=int(m->getSettingValue<int64_t>("fps"));c.codec=Codec(m->getSettingValue<int64_t>("encoder"));c.quality=int(m->getSettingValue<int64_t>("quality"));}
 c.tail=int(m->getSettingValue<int64_t>("tail"));c.hideHud=m->getSettingValue<bool>("hide-hud");c.hideAudio=m->getSettingValue<bool>("hide-audio-graphics");c.autoMerge=m->getSettingValue<bool>("auto-merge");c.pbo=m->getSettingValue<bool>("pbo");c.progress=m->getSettingValue<bool>("show-progress");c.supersample=int(m->getSettingValue<int64_t>("supersample"));c.nvencPreset=int(m->getSettingValue<int64_t>("nvenc-preset"));c.bitrate=int(m->getSettingValue<int64_t>("bitrate-mbps"));c.motionSamples=1<<std::clamp(int(m->getSettingValue<int64_t>("motion-samples")),0,4);c.shutter=int(m->getSettingValue<int64_t>("motion-shutter"));c.music=int(m->getSettingValue<int64_t>("music-volume"));c.effects=int(m->getSettingValue<int64_t>("effects-volume"));c.skipPreview=m->getSettingValue<bool>("skip-preview");c.validate();return c;
}
static bool offscreenVisit=false;
static GLuint outerCaptureFbo=0;static int outerCaptureW=0,outerCaptureH=0;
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
 std::unique_ptr<gl::API> api;GLuint fbo=0,tex=0,depth=0,resolveFbo=0,resolveTex=0,nativeFbo=0,nativeTex=0;int nativeW=0,nativeH=0;int w=0,h=0,rw=0,rh=0;
 using BufferData=void(APIENTRY*)(GLenum,std::ptrdiff_t,const void*,GLenum);
 using MapBufferRange=void*(APIENTRY*)(GLenum,std::ptrdiff_t,std::ptrdiff_t,GLbitfield);
 using UnmapBuffer=GLboolean(APIENTRY*)(GLenum);
 using Blit=void(APIENTRY*)(GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLbitfield,GLenum);
 gl::Gen genBuffers=nullptr;gl::Del delBuffers=nullptr;BufferData bufferData=nullptr;MapBufferRange mapBuffer=nullptr;UnmapBuffer unmapBuffer=nullptr;Blit blit=nullptr;
 std::array<GLuint,3> buffers{};size_t head=0,pending=0;bool async=false,native=false;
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
 uint64_t allocatedGpuBytes()const{
  uint64_t total=0;auto imageBytes=[](int width,int height){return uint64_t(width)*height*4;};
  if(tex)total+=imageBytes(rw,rh);if(depth)total+=imageBytes(rw,rh);if(resolveTex)total+=imageBytes(w,h);if(nativeTex)total+=imageBytes(nativeW,nativeH);
  for(auto b:buffers)if(b)total+=bytes();return total;
 }
 void close(){
  if(api){if(delBuffers&&std::any_of(buffers.begin(),buffers.end(),[](GLuint b){return b!=0;}))delBuffers(GLsizei(buffers.size()),buffers.data());if(depth)api->delR(1,&depth);if(fbo)api->delF(1,&fbo);if(resolveFbo)api->delF(1,&resolveFbo);if(nativeFbo)api->delF(1,&nativeFbo);if(tex)glDeleteTextures(1,&tex);if(resolveTex)glDeleteTextures(1,&resolveTex);if(nativeTex)glDeleteTextures(1,&nativeTex);}
  buffers={};head=pending=0;async=false;native=false;nativeFbo=nativeTex=0;nativeW=nativeH=0;temporal=TemporalAccumulator{};std::vector<unsigned char>().swap(temporalFrame);samples=1;depth=fbo=tex=resolveFbo=resolveTex=0;api.reset();
 }
 void open(Config c,bool nativeCapture){
  close();native=nativeCapture;samples=c.samples();api=std::make_unique<gl::API>();w=c.width;h=c.height;rw=native?w:c.renderWidth();rh=native?h:c.renderHeight();GLint max=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&max);GLint maxR=0;glGetIntegerv(0x84E8,&maxR);
  if(rw>max||rh>max||rw>maxR||rh>maxR)throw std::runtime_error("Supersampling exceeds GPU texture or renderbuffer limit");
  if(native||rw!=w||rh!=h)blit=gl::load<Blit>("glBlitFramebuffer");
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
   }catch(const std::exception& e){if(delBuffers&&std::any_of(buffers.begin(),buffers.end(),[](GLuint b){return b!=0;}))delBuffers(GLsizei(buffers.size()),buffers.data());buffers={};async=false;for(int i=0;i<16&&glGetError()!=GL_NO_ERROR;++i){}log::warn("Showcase: PBO unavailable, using Compatibility: {}",e.what());}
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
  {struct Guard{Guard(GLuint f,int w,int h){offscreenVisit=true;outerCaptureFbo=f;outerCaptureW=w;outerCaptureH=h;}~Guard(){offscreenVisit=false;outerCaptureFbo=0;}} guard(fbo,rw,rh);layer->visit();}if(hideHud&&hud)hud->setVisible(wasVisible);
  api->bindF(gl::READ_FRAMEBUFFER,fbo);
  if(resolveFbo){glDisable(GL_SCISSOR_TEST);api->bindF(gl::DRAW_FRAMEBUFFER,resolveFbo);blit(0,0,rw,rh,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_LINEAR);api->bindF(gl::READ_FRAMEBUFFER,resolveFbo);}
  api->bindBuffer(gl::PACK_BUFFER,async?buffers[(head+pending)%buffers.size()]:0);glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_PACK_ROW_LENGTH,0);glPixelStorei(GL_PACK_SKIP_ROWS,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);
  glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,async?nullptr:pixels.data());auto err=glGetError();
  api->bindBuffer(gl::PACK_BUFFER,packBuffer);glPixelStorei(GL_PACK_ALIGNMENT,pack);glPixelStorei(GL_PACK_ROW_LENGTH,rowLength);glPixelStorei(GL_PACK_SKIP_ROWS,skipRows);glPixelStorei(GL_PACK_SKIP_PIXELS,skipPixels);api->bindF(gl::DRAW_FRAMEBUFFER,draw);api->bindF(gl::READ_FRAMEBUFFER,read);glViewport(vp[0],vp[1],vp[2],vp[3]);if(scissor)glEnable(GL_SCISSOR_TEST);else glDisable(GL_SCISSOR_TEST);glColorMask(color[0],color[1],color[2],color[3]);glDepthMask(depthMask);glClearColor(clear[0],clear[1],clear[2],clear[3]);
  if(err!=GL_NO_ERROR)throw std::runtime_error("OpenGL error during capture: "+std::to_string(err));
  if(async)++pending;else if(samples>1){temporal.add(pixels);if(lastSample){temporal.finish(pixels);encoder.push(std::move(pixels));}else temporalFrame.swap(pixels);}else encoder.push(std::move(pixels));
 }
 // Read the original game-layer draw before sibling overlays are rendered.
 // Preserve the game's own shader textures and viewport; scale the completed native frame.
 void nativeFrame(GLint source,const GLint* viewport,GLint sourceSamples,Process& encoder,bool lastSample){
  if(viewport[2]<=0||viewport[3]<=0)throw std::runtime_error("Native capture has no valid viewport");
  if(async&&pending==buffers.size())collect(encoder);
  std::vector<unsigned char> pixels;if(!async){if(samples>1){pixels.swap(temporalFrame);if(pixels.empty())pixels=encoder.acquire(bytes());else pixels.resize(bytes());}else pixels=encoder.acquire(bytes());}
  GLint draw=0,read=0,oldTex=0,pack=0,packBuffer=0,rowLength=0,skipRows=0,skipPixels=0;
  auto scissor=glIsEnabled(GL_SCISSOR_TEST);
  glGetIntegerv(gl::FRAMEBUFFER_BINDING,&draw);glGetIntegerv(gl::READ_BINDING,&read);glGetIntegerv(GL_TEXTURE_BINDING_2D,&oldTex);
  glGetIntegerv(GL_PACK_ALIGNMENT,&pack);glGetIntegerv(gl::PACK_BUFFER_BINDING,&packBuffer);glGetIntegerv(GL_PACK_ROW_LENGTH,&rowLength);glGetIntegerv(GL_PACK_SKIP_ROWS,&skipRows);glGetIntegerv(GL_PACK_SKIP_PIXELS,&skipPixels);
  for(int i=0;i<16&&glGetError()!=GL_NO_ERROR;++i){}
  glDisable(GL_SCISSOR_TEST);
  GLenum error=GL_NO_ERROR;
  GLint x=viewport[0],y=viewport[1],sw=viewport[2],sh=viewport[3];GLuint input=GLuint(source);
  // Multisampled color must first be resolved at its original size.
  if(sourceSamples>0){
   if(nativeW!=sw||nativeH!=sh||!nativeFbo){
    if(nativeFbo)api->delF(1,&nativeFbo);if(nativeTex)glDeleteTextures(1,&nativeTex);
    nativeFbo=nativeTex=0;nativeW=sw;nativeH=sh;
    api->genF(1,&nativeFbo);api->bindF(gl::FRAMEBUFFER,nativeFbo);colorTexture(nativeTex,sw,sh);
    if(api->check(gl::FRAMEBUFFER)!=gl::COMPLETE)error=0x0506;
   }
   if(error==GL_NO_ERROR){
    api->bindF(gl::READ_FRAMEBUFFER,input);api->bindF(gl::DRAW_FRAMEBUFFER,nativeFbo);
    blit(x,y,x+sw,y+sh,0,0,sw,sh,GL_COLOR_BUFFER_BIT,GL_NEAREST);
    input=nativeFbo;x=y=0;
   }
  }
  if(error==GL_NO_ERROR){
   api->bindF(gl::READ_FRAMEBUFFER,input);api->bindF(gl::DRAW_FRAMEBUFFER,fbo);
   blit(x,y,x+sw,y+sh,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_LINEAR);
   api->bindF(gl::READ_FRAMEBUFFER,fbo);api->bindBuffer(gl::PACK_BUFFER,async?buffers[(head+pending)%buffers.size()]:0);
   glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_PACK_ROW_LENGTH,0);glPixelStorei(GL_PACK_SKIP_ROWS,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);
   glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,async?nullptr:pixels.data());error=glGetError();
  }
  api->bindBuffer(gl::PACK_BUFFER,packBuffer);glPixelStorei(GL_PACK_ALIGNMENT,pack);glPixelStorei(GL_PACK_ROW_LENGTH,rowLength);glPixelStorei(GL_PACK_SKIP_ROWS,skipRows);glPixelStorei(GL_PACK_SKIP_PIXELS,skipPixels);
  api->bindF(gl::DRAW_FRAMEBUFFER,draw);api->bindF(gl::READ_FRAMEBUFFER,read);glBindTexture(GL_TEXTURE_2D,oldTex);if(scissor)glEnable(GL_SCISSOR_TEST);else glDisable(GL_SCISSOR_TEST);
  if(error!=GL_NO_ERROR)throw std::runtime_error("Native framebuffer capture failed: "+std::to_string(error));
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
 State state=State::Idle;Config c;Target target;Process encoder;Pass pass;PlayLayer* active=nullptr;geode::WeakRef<PlayLayer> activeRef;unsigned transitionDepth=0;bool layerWaiting=false;Clock::time_point detachedSince{};bool wasVisible=true,hidden=false,ending=false,readyFrame=false;uint64_t frames=0,endFrame=0;int sampleIndex=0;bool shaderSafe=false,nativeSeen=false,continueUnfocused=true,encoderStarted=false;std::string nativeError;Clock::time_point endTime,started,lastStatus,lastDiskCheck;
 CCLabelBMFont* status=nullptr;uint64_t lastFrames=0;
 MemorySample memoryBefore{},memoryPeak{},memoryAfter{};uint64_t gpuPeak=0;
 void sampleResources(){auto sample=memorySample();if(sample.valid){memoryPeak.valid=true;memoryPeak.working=std::max(memoryPeak.working,sample.working);memoryPeak.privateBytes=std::max(memoryPeak.privateBytes,sample.privateBytes);}gpuPeak=std::max(gpuPeak,target.allocatedGpuBytes());}
 void clearStatus(){if(status){status->removeFromParent();status->release();status=nullptr;}}
 void checkDisk(){
  if(!video()||pass.dir.empty())return;auto now=Clock::now();if(now-lastDiskCheck<std::chrono::seconds(2))return;lastDiskCheck=now;sampleResources();
  std::error_code ec;auto space=fs::space(pass.dir,ec);if(!ec&&space.available<256ull*1024*1024)throw std::runtime_error("Output disk has less than 256 MiB free; recording stopped to preserve the file");
 }
 void report(){
  checkDisk();if(!c.progress||!active||layerWaiting)return;auto now=Clock::now();if(now-lastStatus<std::chrono::milliseconds(500))return;
  double elapsed=std::chrono::duration<double>(now-started).count();double rate=double(frames-lastFrames)/std::chrono::duration<double>(now-lastStatus).count();lastFrames=frames;lastStatus=now;
  auto* director=CCDirector::sharedDirector();auto* scene=director->getRunningScene();if(!scene)return;
  if(!status){status=CCLabelBMFont::create("","bigFont.fnt");status->retain();status->setScale(.36f);status->setAnchorPoint({0,1});auto size=director->getWinSize();status->setPosition({5,size.height-5});scene->addChild(status,10000);}
  std::ostringstream line;line<<std::fixed<<std::setprecision(1);
  line<<(video()?(shaderSafe?"NATIVE":target.asynchronous()?"PBO":"COMPAT"):"AUDIO")<<" | "<<std::clamp(active->getCurrentPercent(),0.f,100.f)<<"% | "<<elapsed<<"s";
  if(video())line<<" | "<<rate<<" FPS | "<<frames<<" frames"<<(c.samples()>1?" | MB":"");status->setString(line.str().c_str());
 }
 std::wstring nameFor(PlayLayer* layer){try{if(layer&&layer->m_level)return safeLevelName(fs::u8path(layer->m_level->m_levelName.c_str()).wstring());}catch(...){}return L"level-untitled";}
 fs::path outputRoot(){auto root=saveDir()/"captures";auto custom=Mod::get()->getSettingValue<std::string>("output-dir");if(!custom.empty()){auto requested=fs::u8path(custom);root=requested.is_absolute()?requested:saveDir()/requested;}return root;}
 fs::path makeDir(PlayLayer* layer){auto root=outputRoot();fs::create_directories(root);auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();for(int i=0;i<1000;++i){auto dir=root/(nameFor(layer)+L"-"+std::to_wstring(stamp)+L"-"+std::to_wstring(i));if(fs::create_directory(dir))return dir;}throw std::runtime_error("Cannot create capture directory");}
 void fail(const std::exception& e){log::error("Showcase: {}",e.what());stop(false,e.what(),true);}
 void captureReport(const std::string& reason,bool completed,uint64_t sent){
  if(pass.dir.empty())return;
  try{
   std::ofstream out(pass.dir/"capture-report.txt",std::ios::app);
   std::error_code sizeError,spaceError;auto size=fs::file_size(pass.video,sizeError);auto free=fs::space(pass.dir,spaceError);
   out<<"Status: "<<(completed?"complete":"incomplete")<<"\nReason: "<<reason<<"\nEncoder: "<<int(c.codec)<<"\nOutput: "<<c.width<<"x"<<c.height<<" @ "<<c.fps<<" fps\nFrames captured: "<<frames<<"\nFrames submitted to FFmpeg stdin: "<<sent<<"\nEncoder diagnostic: "<<(encoderStarted?encoder.diagnostic():"Recording encoder not started")<<"\nCapture mode: "<<(shaderSafe?"Native":"Offscreen")<<"\nWall seconds: "<<std::chrono::duration<double>(Clock::now()-started).count()<<"\n";
   if(!sizeError)out<<"Video file bytes: "<<size<<"\n";
   if(!spaceError)out<<"Available disk bytes: "<<free.available<<"\n";
   auto memoryLine=[&](const char* label,MemorySample m){if(m.valid)out<<"GD memory "<<label<<": working set "<<m.working<<" bytes, private "<<m.privateBytes<<" bytes\n";};
   memoryLine("before",memoryBefore);memoryLine("sampled peak",memoryPeak);memoryLine("after cleanup",memoryAfter);
   out<<"Estimated capture-owned GPU allocation peak bytes: "<<gpuPeak<<"\n";
   out<<"Estimated capture-owned GPU allocation after cleanup bytes: "<<target.allocatedGpuBytes()<<"\n";
   out<<"Encoder resources released: "<<(encoder.resourcesReleased()?"yes":"no")<<"\n";
   out<<"\n";
  }catch(const std::exception& e){log::warn("Showcase: report: {}",e.what());}
 }
 int levelId(PlayLayer* p){return p->m_level?p->m_level->m_levelID.value():0;}
 std::string fingerprint(PlayLayer* p){if(!p->m_level)return {};auto* l=p->m_level;return std::to_string(levelId(p))+":"+std::to_string(l->m_levelRev)+":"+std::to_string(std::hash<std::string_view>{}(std::string_view(l->m_levelString.c_str(),l->m_levelString.size())));}
public:
 static Session& get(){static auto* s=new Session;return *s;}
 bool video()const{return state==State::Video;}
 bool audio()const{return state==State::Audio;}
 bool armed()const{return state==State::ArmVideo||state==State::ArmAudio;}
 bool recording()const{return video()||audio();}
 bool owns(PlayLayer* layer)const{return recording()&&active==layer;}
 bool tickingVideo()const{auto layer=activeRef.lock();return !transitionDepth&&!layerWaiting&&captureTick(video(),layer.data()!=nullptr,layer.data()&&layer->m_isPaused);}
 void startTransition(PlayLayer* layer){if(owns(layer)){++transitionDepth;readyFrame=false;}}
 void endTransition(PlayLayer* layer){if(owns(layer)&&transitionDepth){--transitionDepth;checkLifecycle();}}
 void layerExit(PlayLayer* layer){if(!owns(layer))return;layerWaiting=true;readyFrame=false;detachedSince={};clearStatus();log::info("Showcase: active layer exited scene; waiting for return or confirmed departure");}
 void checkLifecycle(){
  if(!recording())return;
  auto layer=activeRef.lock();
  auto now=Clock::now();
  bool alive=layer.data()!=nullptr;
  bool current=alive&&PlayLayer::get()==layer.data();
  bool running=alive&&layer->isRunning();
  bool paused=alive&&layer->m_isPaused;
  if(paused||transitionDepth||current&&running)detachedSince={};
  else if(detachedSince==Clock::time_point{})detachedSince=now;
  auto presence=layerPresence(alive,current,running,paused,transitionDepth!=0,detachedSince!=Clock::time_point{}&&now-detachedSince>=std::chrono::seconds(2));
  if(presence==LayerPresence::Gone){stop(false,"Level exited (confirmed)");return;}
  bool wasWaiting=layerWaiting;layerWaiting=presence==LayerPresence::Waiting;
  if(layerWaiting){readyFrame=false;if(!wasWaiting)clearStatus();}
  else if(wasWaiting){lastStatus=now;lastFrames=frames;log::info("Showcase: active layer returned; capture resumed");}
 }
 void quitLayer(PlayLayer* layer){if(owns(layer)||(armed()&&PlayLayer::get()==layer))stop(false,"Level quit");}
 bool suppressFocusPause(bool unfocused)const{return ignoreFocusPause(video(),continueUnfocused,unfocused);}
 float dt(float orig)const{return tickingVideo()?1.f/float(c.fps*c.samples()):orig;}
 void openOutputFolder(){try{auto dir=outputRoot();fs::create_directories(dir);if(!openFolder(dir))throw std::runtime_error("Could not open output folder");}catch(const std::exception& e){FLAlertLayer::create("Showcase Studio",e.what(),"OK")->show();}}
 void requestStop(){if(!recording()&&!armed())return;stop(false,"Stop capture keybind");geode::Notification::create("Capture stopped. Existing files retained.",geode::NotificationIcon::Info,3.f)->show();}
 bool skipPreview(GJBaseGameLayer* layer)const{return tickingVideo()&&!shaderSafe&&c.skipPreview&&active==layer&&!offscreenVisit;}
 bool nativeVisit(GJBaseGameLayer* layer)const{return tickingVideo()&&shaderSafe&&readyFrame&&!nativeSeen&&active==layer&&!offscreenVisit;}
 bool hideNativeHud()const{return c.hideHud;}
 void captureNative(GLint source,const GLint* viewport,GLint sourceSamples){
  nativeSeen=true;try{int next=sampleIndex+1;bool last=next==c.samples();if(next>c.samples()-c.exposureSamples())target.nativeFrame(source,viewport,sourceSamples,encoder,last);}catch(const std::exception& e){nativeError=e.what();}
 }
 void arm(bool a){if(recording())stop(false);state=a?State::ArmAudio:State::ArmVideo;log::info("Showcase: {} armed; restart level",a?"audio":"video");}
 void begin(PlayLayer* layer){
  if(recording()){if(owns(layer))stop(false,"Level reset during capture");return;}if(!armed())return;
  auto a=state==State::ArmAudio;state=a?State::Audio:State::Video;active=layer;activeRef=layer;transitionDepth=0;layerWaiting=false;detachedSince={};ending=readyFrame=false;frames=lastFrames=0;sampleIndex=0;nativeSeen=false;nativeError.clear();encoderStarted=false;if(!a)pass={};started=lastStatus=Clock::now();lastDiskCheck=started-std::chrono::seconds(3);memoryBefore=memorySample();memoryPeak=memoryBefore;memoryAfter={};gpuPeak=0;
  try{c=settings();shaderSafe=Mod::get()->getSettingValue<bool>("shader-safe");continueUnfocused=Mod::get()->getSettingValue<bool>("continue-unfocused");int id=levelId(layer);
   if(!a){pass={};pass.dir=makeDir(layer);pass.name=nameFor(layer);pass.id=id;pass.fingerprint=fingerprint(layer);pass.tail=c.tail;pass.lossless=c.codec==Codec::FFV1;pass.video=pass.dir/(pass.lossless?"video.mkv":"video.mp4");checkDisk();if(Mod::get()->getSettingValue<bool>("encoder-preflight")){Process probe;probe.start(exe(),encoderCheckArgs(c),pass.dir/"encoder-check.log",false);if(!probe.finish(15000))throw std::runtime_error("Encoder preflight failed: "+probe.diagnostic()+"; see encoder-check.log");}target.open(c,shaderSafe);log::info("Showcase: {} capture path, {}x{} output",shaderSafe?"native shader-safe":"offscreen",c.width,c.height);encoder.start(exe(),videoArgs(c,pass.video.wstring()),pass.dir/"video.log",true);encoderStarted=true;sampleResources();}
   else{if(!pass.complete||pass.fingerprint!=fingerprint(layer)||pass.id!=id||pass.tail!=c.tail){pass={};pass.dir=makeDir(layer);pass.name=nameFor(layer);pass.id=id;pass.fingerprint=fingerprint(layer);pass.tail=c.tail;}pass.audio=pass.dir/"audio.wav";for(int i=1;fs::exists(pass.audio);++i){if(i>999)throw std::runtime_error("Too many audio retries");pass.audio=pass.dir/("audio-"+std::to_string(i)+".wav");}pass.audioComplete=false;AudioTap::instance().open(pass.audio,c.music,c.effects);}
   log::info("Showcase: capture started, level {}",id);
  }catch(const std::exception& e){fail(e);}
 }
 void afterReset(PlayLayer* layer){if(audio()&&active==layer&&c.hideAudio){wasVisible=layer->isVisible();hidden=true;layer->setVisible(false);}}
 void complete(PlayLayer* layer){if(recording()&&active==layer&&!ending){ending=true;endFrame=frames+uint64_t(c.tail)*c.fps;endTime=Clock::now()+std::chrono::seconds(c.tail);}}
 void afterUpdate(bool videoTick){if(video())readyFrame=videoTick&&tickingVideo();if(audio()&&!layerWaiting&&!transitionDepth){try{AudioTap::instance().drain();if(ending&&Clock::now()>=endTime)stop(true);else report();}catch(const std::exception& e){fail(e);}}}
 void afterDraw(){checkLifecycle();if(!video()||!readyFrame)return;if(!tickingVideo()){readyFrame=false;return;}readyFrame=false;if(!active||PlayLayer::get()!=active)return;try{if(shaderSafe){if(!nativeError.empty())throw std::runtime_error(nativeError);if(!nativeSeen)throw std::runtime_error("Native game-layer visit not observed");nativeSeen=false;}++sampleIndex;bool last=sampleIndex==c.samples();if(!shaderSafe&&sampleIndex>c.samples()-c.exposureSamples())target.frame(active,c.hideHud,encoder,last);if(last){sampleIndex=0;++frames;if(ending&&frames>=endFrame){stop(true);return;}}report();}catch(const std::exception& e){fail(e);}}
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
 void stop(bool completed,std::string reason="",bool notify=false){
  auto old=state;auto layer=activeRef.lock();state=State::Idle;readyFrame=false;transitionDepth=0;layerWaiting=false;detachedSince={};clearStatus();
  if(hidden&&layer.data())layer->setVisible(wasVisible);hidden=false;active=nullptr;activeRef.swap(nullptr);
  if(old==State::Video){
   if(reason.empty())reason=completed?"Level completed":"Capture cancelled";
   bool ok=false;auto captured=frames;sampleResources();
   try{if(encoderStarted&&!encoder.failed())target.flush(encoder);else frames-=std::min<uint64_t>(frames,target.pendingFrames());}
   catch(const std::exception& e){reason+="; flushing frames: "+std::string(e.what());completed=false;notify=true;log::error("Showcase: flushing frames: {}",e.what());}
   target.close();
   try{if(encoderStarted){ok=encoder.finish();if(!ok){reason+="; "+encoder.diagnostic();notify=true;}}else encoder.abort();}
   catch(const std::exception& e){reason+="; "+std::string(e.what());encoder.abort();notify=true;}
   auto sent=encoderStarted?encoder.framesWritten():0;pass.complete=ok&&completed&&frames>0&&sent==frames;pass.videoSec=double(sent)/c.fps;
   if(completed&&!pass.complete){reason+="; capture was incomplete";notify=true;}
   log::info("Showcase: {} frames captured, {} sent, {} seconds, complete={}, reason={}",captured,sent,pass.videoSec,pass.complete,reason);
   memoryAfter=memorySample();captureReport(reason,pass.complete,sent);
   if(notify){geode::Notification::create("Capture failed. See capture-report.txt",geode::NotificationIcon::Error,6.f)->show();}
   else if(pass.complete){geode::Notification::create("Video saved successfully",geode::NotificationIcon::Success,3.f)->show();}
   if(pass.complete){
    try{recordHistory();}catch(const std::exception& e){log::warn("Showcase: history: {}",e.what());}
    if(Mod::get()->getSettingValue<bool>("auto-arm-audio")){state=State::ArmAudio;log::info("Showcase: audio armed; restart the same macro at normal speed");}
   }
  }
  if(old==State::Audio){try{double sec=AudioTap::instance().close();pass.audioSec=sec;pass.audioComplete=completed&&sec>0;log::info("Showcase: audio {} seconds, complete={}",sec,completed);if(completed&&pass.complete&&c.autoMerge){auto error=mergeLast(false);if(!error.empty())log::warn("Showcase: {}",error);}}catch(const std::exception& e){pass.audioComplete=false;log::error("Showcase: audio/merge: {}",e.what());}}
 }
};
}

namespace ss {
class StudioPopup : public geode::Popup {
 static inline StudioPopup* current=nullptr;
 enum Page{Video,Capture,Tools,Always};
 struct Control {CCLabelBMFont* text=nullptr;CCLayerColor* fill=nullptr;CCMenuItemSpriteExtra* item=nullptr;float width=0;};
 std::array<std::vector<CCNode*>,3> pages;
 std::array<Control,40> controls{};
 bool shaderSafe=true;
 std::array<geode::TextInput*,9> inputs{};
 std::array<int,9> inputPages{Video,Video,Video,Video,Capture,Video,Capture,Capture,Capture};
 int page=Video,slot=1;
 Config draft;
 CCLabelBMFont* summary=nullptr;
 CCLabelBMFont* toolHint=nullptr;
 CCLabelBMFont* renderHint=nullptr;
 CCLabelBMFont* captureHint=nullptr;
 bool autoArm=false;
 void track(CCNode* n,int p){if(p!=Always)pages[p].push_back(n);}
 CCLayerColor* rect(float x,float y,float w,float h,ccColor4B color,int p=Always,int z=1){
  auto* node=CCLayerColor::create(color,w,h);node->setPosition({x,y});m_mainLayer->addChild(node,z);track(node,p);return node;
 }
 CCLabelBMFont* label(const char* value,float x,float y,float scale=.30f,int p=Always,bool left=false,ccColor3B tint={210,220,232}){
  auto* node=CCLabelBMFont::create(value,"bigFont.fnt");node->setScale(scale);node->setColor(tint);if(left)node->setAnchorPoint({0,.5f});node->setPosition({x,y});m_mainLayer->addChild(node,3);track(node,p);return node;
 }
 void panel(float x,float y,float w,float h,int p){
  rect(x,y,w,h,{52,72,93,255},p);rect(x+1,y+1,w-2,h-2,{20,30,44,255},p,2);
 }
 void button(const char* title,int tag,float x,float y,float w,float h,int p=Always,ccColor4B color={44,62,82,255},float scale=.34f){
  auto* node=CCNode::create();node->setContentSize({w,h});node->setAnchorPoint({.5f,.5f});
  auto* edge=CCLayerColor::create({69,94,119,255},w,h);node->addChild(edge);
  auto* fill=CCLayerColor::create(color,w-2,h-2);fill->setPosition({1,1});node->addChild(fill);
  auto* text=CCLabelBMFont::create(title,"bigFont.fnt");text->limitLabelWidth(w-10,scale,.17f);text->setPosition({w/2,h/2});node->addChild(text,2);
  auto* item=CCMenuItemSpriteExtra::create(node,this,menu_selector(StudioPopup::clicked));item->setPosition({x,y});item->setTag(tag);m_buttonMenu->addChild(item);track(item,p);
  controls[tag]={text,fill,item,w};
 }
 void value(int tag,const std::string& str,ccColor3B color={226,234,244},bool selected=false){
  auto& v=controls[tag];v.text->setString(str.c_str());v.text->limitLabelWidth(v.width-9,.31f,.16f);v.text->setColor(color);v.fill->setColor(selected?ccColor3B{36,87,94}:ccColor3B{37,51,70});
 }
 void toggle(int tag,bool on){value(tag,on?"ON":"OFF",on?ccColor3B{164,255,194}:ccColor3B{181,191,205},on);}
 void field(size_t i,const char* caption,float x,float y,float w,int p,bool left=false){
  if(left)label(caption,x-w/2-9,y,.26f,p,false);else label(caption,x,y+20,.27f,p);
  auto* field=geode::TextInput::create(w,caption);field->setCommonFilter(geode::CommonFilter::Uint);field->setMaxCharCount(5);field->setScale(.76f);field->setPosition({x,y});m_mainLayer->addChild(field,4);track(field,p);inputs[i]=field;
 }
 void rowField(size_t i,const char* caption,float y,float x=280.f,float width=76.f){
  label(caption,210,y,.27f,Capture,true);
  auto* node=geode::TextInput::create(width,caption);node->setCommonFilter(geode::CommonFilter::Uint);node->setMaxCharCount(3);node->setScale(.70f);node->setPosition({x,y});m_mainLayer->addChild(node,4);track(node,Capture);inputs[i]=node;
 }
 void setPage(int next){
  page=next;
  for(size_t i=0;i<pages.size();++i)for(auto* node:pages[i])node->setVisible(int(i)==page);
  for(auto& control:controls)if(control.item)control.item->setEnabled(control.item->isVisible());
  for(size_t i=0;i<inputs.size();++i){if(inputPages[i]!=page)unfocus(inputs[i]);inputs[i]->setEnabled(inputPages[i]==page);}
  for(int i=0;i<3;++i){auto& tab=controls[30+i];tab.fill->setColor(i==page?ccColor3B{44,100,124}:ccColor3B{35,48,66});tab.text->setColor(i==page?ccColor3B{190,247,255}:ccColor3B{181,194,210});}
 }
 void refresh(){
  static constexpr const char* codecs[]={"HEVC NVENC","H.264 NVENC","Software H.264","FFV1 lossless","HEVC NVENC 10-bit"};
  value(3,codecs[int(draft.codec)]);
  toggle(4,!draft.hideHud);toggle(5,!draft.hideAudio);toggle(6,draft.autoMerge);
  value(13,draft.pbo?"PBO":"Sync",{205,238,255},draft.pbo);
  static constexpr const char* aa[]={"1x","1.5x","2x"};value(14,shaderSafe?"N/A":aa[draft.supersample],shaderSafe?ccColor3B{130,145,163}:ccColor3B{226,234,244});value(25,shaderSafe?"Shader safe":"Offscreen",{205,238,255},true);bool nvenc=draft.codec==Codec::Hevc||draft.codec==Codec::H264||draft.codec==Codec::Hevc10;value(15,nvenc?"P"+std::to_string(draft.nvencPreset):"N/A",nvenc?ccColor3B{226,234,244}:ccColor3B{130,145,163});
  toggle(22,draft.progress);if(shaderSafe)value(23,"N/A",{130,145,163});else toggle(23,draft.skipPreview);toggle(24,autoArm);
  value(20,draft.motionSamples==1?"OFF":std::to_string(draft.motionSamples)+"x",{205,238,255},draft.motionSamples>1);
  auto name=Mod::get()->getSettingValue<std::string>("preset-name-"+std::to_string(slot));if(name.empty())name="Slot "+std::to_string(slot);
  value(16,std::to_string(slot)+": "+name);
  auto saved=Mod::get()->getSavedValue<std::string>("user-preset-"+std::to_string(slot),"");toolHint->setString(saved.empty()?"Selected slot is empty":"Selected slot contains a saved preset");
  toolHint->limitLabelWidth(350,.27f,.18f);
  updateSummary();
 }
 void updateSummary(){
  auto str=std::string(inputs[0]->getString().c_str())+" x "+inputs[1]->getString().c_str()+"  /  "+inputs[2]->getString().c_str()+" FPS";
  summary->setString(str.c_str());summary->limitLabelWidth(300,.28f,.17f);
  auto readout=shaderSafe?"Native source / scaled output":"Full-resolution offscreen output";renderHint->setString(readout);renderHint->limitLabelWidth(350,.22f,.16f);
  bool motion=draft.motionSamples>1&&inputs[6]->getString()!="0";captureHint->setString(motion?"Motion blur uses sync readback":"PBO available when motion blur is off");captureHint->limitLabelWidth(170,.21f,.14f);
 }
 void load(Config c){
  draft=c;
  int values[]={c.width,c.height,c.fps,c.quality,c.tail,c.bitrate,c.shutter,c.music,c.effects,0};
  for(size_t i=0;i<9;++i)inputs[i]->setString(std::to_string(values[i]).c_str());
  refresh();
 }
 int number(size_t i){
  std::string raw=inputs[i]->getString().c_str();size_t used=0;int result=std::stoi(raw,&used);if(used!=raw.size())throw std::runtime_error("Invalid number");return result;
 }
 Config read(){
  Config c=draft;c.width=number(0);c.height=number(1);c.fps=number(2);c.quality=number(3);c.tail=number(4);c.bitrate=number(5);c.shutter=number(6);c.music=number(7);c.effects=number(8);c.validate();return c;
 }
 bool apply(){
  if(Session::get().recording())return false;
  try{
   auto c=read();auto* m=Mod::get();
   m->setSettingValue<int64_t>("width",c.width);m->setSettingValue<int64_t>("height",c.height);m->setSettingValue<int64_t>("fps",c.fps);m->setSettingValue<int64_t>("quality",c.quality);m->setSettingValue<int64_t>("tail",c.tail);m->setSettingValue<int64_t>("encoder",int(c.codec));
   m->setSettingValue<bool>("hide-hud",c.hideHud);m->setSettingValue<bool>("hide-audio-graphics",c.hideAudio);m->setSettingValue<bool>("auto-merge",c.autoMerge);
   m->setSettingValue<bool>("pbo",c.pbo);m->setSettingValue<bool>("show-progress",c.progress);m->setSettingValue<int64_t>("supersample",c.supersample);m->setSettingValue<int64_t>("nvenc-preset",c.nvencPreset);
   m->setSettingValue<int64_t>("bitrate-mbps",c.bitrate);m->setSettingValue<int64_t>("motion-samples",c.motionSamples==16?4:c.motionSamples==8?3:c.motionSamples==4?2:c.motionSamples==2?1:0);m->setSettingValue<int64_t>("motion-shutter",c.shutter);m->setSettingValue<int64_t>("music-volume",c.music);m->setSettingValue<int64_t>("effects-volume",c.effects);m->setSettingValue<bool>("skip-preview",c.skipPreview);m->setSettingValue<bool>("auto-arm-audio",autoArm);m->setSettingValue<bool>("shader-safe",shaderSafe);
   m->setSettingValue<int64_t>("preset",3);
   auto saved=m->saveData();if(saved.isErr())log::warn("Showcase: could not persist settings");
   draft=c;refresh();log::info("Showcase: applied {}x{} at {} FPS",c.width,c.height,c.fps);return true;
  }catch(const std::exception&){FLAlertLayer::create("Invalid settings","Even dimensions: 640-7680 x 360-4320. FPS 30-240; CQ 0-35; tail 0-10; bitrate 0-500; shutter and volumes 0-100.","OK")->show();return false;}
 }
 void clicked(CCObject* sender){
  int tag=static_cast<CCNode*>(sender)->getTag();
  if(tag>=30&&tag<=32){setPage(tag-30);return;}
  if((tag>=0&&tag<=2)||tag==27){
   auto p=preset(tag==27?0:tag);if(tag==27){p.width=2560;p.height=1440;p.quality=17;}draft.width=p.width;draft.height=p.height;draft.fps=p.fps;draft.quality=p.quality;draft.codec=p.codec;
   inputs[0]->setString(std::to_string(p.width).c_str());inputs[1]->setString(std::to_string(p.height).c_str());inputs[2]->setString(std::to_string(p.fps).c_str());inputs[3]->setString(std::to_string(p.quality).c_str());refresh();return;
  }
  if(tag==3)draft.codec=Codec((int(draft.codec)+1)%5);
  else if(tag==4)draft.hideHud=!draft.hideHud;
  else if(tag==5)draft.hideAudio=!draft.hideAudio;
  else if(tag==6)draft.autoMerge=!draft.autoMerge;
  else if(tag==13)draft.pbo=!draft.pbo;
  else if(tag==14){if(shaderSafe){FLAlertLayer::create("Shader-safe capture","This mode records the native game framebuffer and scales to the output resolution. Switch to Offscreen to use SSAA.","OK")->show();return;}draft.supersample=(draft.supersample+1)%3;}
  else if(tag==25)shaderSafe=!shaderSafe;
  else if(tag==15){if(draft.codec==Codec::X264||draft.codec==Codec::FFV1)return;draft.nvencPreset=draft.nvencPreset%7+1;}
  else if(tag==16)slot=slot%3+1;
  else if(tag==20)draft.motionSamples=draft.motionSamples==16?1:draft.motionSamples*2;
  else if(tag==22)draft.progress=!draft.progress;
  else if(tag==23){if(shaderSafe)return;draft.skipPreview=!draft.skipPreview;}
  else if(tag==24)autoArm=!autoArm;
  else if(tag==7){if(apply())geode::Notification::create("Settings saved",geode::NotificationIcon::Success,2.f)->show();return;}
  else if(tag==8||tag==9){
   if(!PlayLayer::get()){FLAlertLayer::create("Showcase Studio","Open a level first.","OK")->show();return;}
   if(!apply())return;Session::get().arm(tag==9);onClose(nullptr);
   FLAlertLayer::create("Showcase Studio",tag==8?"Video armed. Restart the level with your macro ready.":"Audio armed. Disable speedhack and restart the same level.","OK")->show();return;
  }
  else if(tag==10){Session::get().stop(false);onClose(nullptr);return;}
  else if(tag==11){onClose(nullptr);geode::openKeybindsPopup(geode::KeybindCategory::Universal,Mod::get());return;}
  else if(tag==12){if(apply()){onClose(nullptr);geode::openSettingsPopup(Mod::get());}return;}
  else if(tag==17){
   try{auto* m=Mod::get();m->setSavedValue<std::string>("user-preset-"+std::to_string(slot),serializePreset(read()));auto saved=m->saveData();if(saved.isErr())throw std::runtime_error("Could not save preset to disk");refresh();FLAlertLayer::create("Preset","Saved to selected slot.","OK")->show();}catch(const std::exception& e){FLAlertLayer::create("Preset",e.what(),"OK")->show();}return;
  }
  else if(tag==18){try{auto saved=Mod::get()->getSavedValue<std::string>("user-preset-"+std::to_string(slot),"");if(saved.empty())throw std::runtime_error("This preset slot is empty.");load(deserializePreset(saved));}catch(const std::exception& e){FLAlertLayer::create("Preset",e.what(),"OK")->show();}return;}
  else if(tag==21){Session::get().showHistory();return;}
  else if(tag==26){Session::get().openOutputFolder();return;}
  else if(tag==19){geode::createQuickPopup("Manual merge","Merge the last completed pair? The audio offset in Advanced is applied. Originals are retained.","Cancel","Merge",[](FLAlertLayer*,bool yes){if(!yes)return;auto error=Session::get().mergeLast(true);FLAlertLayer::create("Showcase Studio",error.empty()?"Merged successfully.":error.c_str(),"OK")->show();});return;}
  refresh();
 }
 bool init(){
  if(!geode::Popup::init(400.f,300.f))return false;
  m_bgSprite->setColor({61,81,104});
  m_buttonMenu->setPosition({0,0});m_buttonMenu->setAnchorPoint({0,0});m_buttonMenu->ignoreAnchorPointForPosition(false);
  rect(7,7,386,286,{13,22,34,255});
  setTitle("Showcase Studio","bigFont.fnt",.60f,19.f);
  label("v0.5.0",365,281,.23f,Always,false,{149,174,197});
  summary=label("",200,260,.26f,Always,false,{155,217,235});
  button("Video",30,74,237,118,22);button("Capture",31,200,237,118,22);button("Tools",32,326,237,118,22);
  panel(15,159,370,61,Video);label("QUICK PRESETS",25,209,.25f,Video,true,{140,202,223});label("Capture",253,209,.22f,Video);button("Shader safe",25,329,209,99,17,Video);
  button("1080p60",0,65,183,82,22,Video);button("1440p60",27,155,183,82,22,Video);button("4K60",1,245,183,82,22,Video);button("4K120",2,335,183,82,22,Video);
  renderHint=label("",200,166,.22f,Video,false,{154,180,199});
  panel(15,94,370,59,Video);label("OUTPUT",25,143,.25f,Video,true,{140,202,223});
  field(0,"Width",53,110,73,Video);field(1,"Height",126,110,73,Video);field(2,"FPS",199,110,64,Video);field(3,"CQ / CRF",270,110,65,Video);field(5,"Mbps",344,110,65,Video);
  panel(15,50,370,38,Video);
  label("Encoder",24,78,.23f,Video,true);button("HEVC NVENC",3,105,62,154,20,Video);
  label("SSAA",210,78,.23f,Video);button("1x",14,210,62,52,20,Video);
  label("NVENC",267,78,.23f,Video);button("P6",15,267,62,52,20,Video);
  label("Readback",339,78,.23f,Video);button("Sync",13,339,62,83,20,Video);
  panel(15,50,180,170,Capture);panel(201,50,184,170,Capture);
  label("CAPTURE OPTIONS",25,209,.25f,Capture,true,{140,202,223});
  label("AUDIO / MOTION",211,209,.25f,Capture,true,{140,202,223});
  const char* leftLabels[]={"Gameplay HUD","Audio graphics","Auto merge","Show progress","Skip preview","Auto arm audio"};
  int leftTags[]={4,5,6,22,23,24};
  for(int i=0;i<6;++i){float y=188-i*23;label(leftLabels[i],24,y,.25f,Capture,true);button("OFF",leftTags[i],164,y,44,19,Capture);}
  rowField(4,"Tail (sec)",188,348,72);
  label("Motion blur",210,165,.27f,Capture,true);button("OFF",20,348,165,61,20,Capture);
  rowField(6,"Shutter %",142,348,72);rowField(7,"Music %",119,348,72);rowField(8,"Effects %",96,348,72);
  captureHint=label("",293,68,.22f,Capture,false,{159,181,201});
  panel(15,137,370,83,Tools);label("USER PRESETS",25,209,.25f,Tools,true,{140,202,223});
  button("Slot 1",16,98,184,145,24,Tools);button("Save preset",17,222,184,91,24,Tools);button("Load preset",18,330,184,91,24,Tools);
  toolHint=label("",200,151,.27f,Tools,false,{159,181,201});
  panel(15,50,370,81,Tools);label("UTILITIES",25,120,.25f,Tools,true,{140,202,223});button("Open folder",26,320,120,110,16,Tools);
  button("History",21,107,99,160,23,Tools);button("Merge last",19,293,99,160,23,Tools);
  button("Keybinds",11,107,70,160,23,Tools);button("Advanced / paths",12,293,70,160,23,Tools);
  rect(15,44,370,1,{65,89,113,255});
  button("Apply",7,51,26,70,27,Always,{47,66,85,255});
  button("Arm video",8,144,26,108,27,Always,{25,102,77,255},.38f);
  button("Arm audio",9,261,26,108,27,Always,{31,81,120,255},.38f);
  button(Session::get().armed()?"Disarm":"Close",10,350,26,67,27,Always,{73,53,67,255});
  autoArm=Mod::get()->getSettingValue<bool>("auto-arm-audio");shaderSafe=Mod::get()->getSettingValue<bool>("shader-safe");
  try{load(settings());}catch(...){load(preset(2));}
  for(size_t i=0;i<3;++i)inputs[i]->setCallback([this](std::string const&){updateSummary();});
  inputs[6]->setCallback([this](std::string const&){updateSummary();});
  setPage(Video);return true;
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
 geode::listenForKeybindSettingPresses("stop-capture",[](geode::Keybind const&,bool down,bool repeat,double){if(down&&!repeat)ss::Session::get().requestStop();});
}

class $modify(SSPlay,PlayLayer){
 void resetLevel(){auto& s=ss::Session::get();s.begin(this);PlayLayer::resetLevel();s.afterReset(this);}
 void levelComplete(){PlayLayer::levelComplete();ss::Session::get().complete(this);}
 void onQuit(){ss::Session::get().quitLayer(this);PlayLayer::onQuit();}
 void onExit(){ss::Session::get().layerExit(this);PlayLayer::onExit();}
 void resume(){auto& s=ss::Session::get();s.startTransition(this);PlayLayer::resume();s.endTransition(this);}
 void pauseGame(bool unfocused){auto& s=ss::Session::get();
  if(s.owns(this)&&s.suppressFocusPause(unfocused))return;
  s.startTransition(this);
  PlayLayer::pauseGame(unfocused);
  s.endTransition(this);
  if(s.owns(this)&&s.audio()&&m_isPaused)s.stop(false,unfocused?"Audio pass lost focus":"Audio pass paused",true);
 }
};
class $modify(SSScheduler,CCScheduler){
 void update(float dt){auto& s=ss::Session::get();s.checkLifecycle();bool tick=s.tickingVideo();CCScheduler::update(s.dt(dt));s.afterUpdate(tick);}
};
class $modify(SSBase,GJBaseGameLayer){
 void visit(){auto& session=ss::Session::get();if(session.skipPreview(this))return;
  if(!session.nativeVisit(this)){GJBaseGameLayer::visit();return;}
  GLint source=0,viewport[4]{},samples=0;glGetIntegerv(ss::gl::FRAMEBUFFER_BINDING,&source);glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(0x80A9,&samples);
  auto* hud=this->m_uiLayer;bool visible=hud&&hud->isVisible();bool hide=session.hideNativeHud();if(hide&&hud)hud->setVisible(false);
  GJBaseGameLayer::visit();if(hide&&hud)hud->setVisible(visible);
  if(session.nativeVisit(this))session.captureNative(source,viewport,samples);
 }
};
class $modify(SSRenderTexture,CCRenderTexture){
 void end(){CCRenderTexture::end();if(ss::offscreenVisit&&ss::outerCaptureFbo){GLint current=0;glGetIntegerv(ss::gl::FRAMEBUFFER_BINDING,&current);if(GLuint(current)==ss::outerCaptureFbo)glViewport(0,0,ss::outerCaptureW,ss::outerCaptureH);}}
};
class $modify(SSDirector,CCDirector){
 void drawScene(){CCDirector::drawScene();ss::Session::get().afterDraw();}
};
class $modify(SSPause,PauseLayer){
 void customSetup(){
  PauseLayer::customSetup();auto* menu=CCMenu::create();auto size=CCDirector::sharedDirector()->getWinSize();menu->setPosition({size.width/2,36});menu->setID("showcase-controls"_spr);
  auto add=[&](const char* title,SEL_MenuHandler callback,float x){auto* label=CCLabelBMFont::create(title,"bigFont.fnt");label->setScale(.42f);auto* btn=CCMenuItemSpriteExtra::create(label,this,callback);btn->setPosition({x,0});menu->addChild(btn);};
  add("Showcase Studio",menu_selector(SSPause::onStudio),0);addChild(menu,100);
 }
 void onStudio(CCObject*){ss::StudioPopup::open();}
 void onVideo(CCObject*){ss::Session::get().arm(false);FLAlertLayer::create("Showcase Studio","Video armed. Restart the level with your Mega Hack macro ready. Presets: Geode mod settings.","OK")->show();}
 void onAudio(CCObject*){ss::Session::get().arm(true);FLAlertLayer::create("Showcase Studio","Audio armed. Disable speedhack and restart the SAME level using the same macro.","OK")->show();}
 void onCancel(CCObject*){ss::Session::get().stop(false);FLAlertLayer::create("Showcase Studio","Capture cancelled. Existing files are retained.","OK")->show();}
};
