#include "Core.hpp"
#include "Wav.hpp"
#include <iostream>
#include <fstream>
#include <array>
void check(bool v,const char* s){if(!v)throw std::runtime_error(s);}
int main(){using namespace ss;auto c=preset(2);check(c.width==3840&&c.height==2160&&c.fps==120,"preset");check(c.bytes()==33177600,"frame bytes");auto a=videoArgs(c,L"a b.mp4");check(std::find(a.begin(),a.end(),L"hevc_nvenc")!=a.end(),"nvenc");check(a.back()==L"a b.mp4","literal path");auto b=mergeArgs(L"v.mp4",L"a.wav",L"o.mp4",false);check(std::find(b.begin(),b.end(),L"copy")!=b.end(),"stream copy");check(matching(15,15.2)&&!matching(15,15.3),"sync guard");check(quote(L"a b")==L"\"a b\"","quotes");check(quote(L"C:\\a\\")==L"\"C:\\a\\\\\"","trailing slash");bool invalid=false;c.width=641;try{c.validate();}catch(...){invalid=true;}check(invalid,"reject odd widths");Wav w;w.open("test.wav",48000);std::vector<float> s(96000,0.125f);w.write(s.data(),s.size());w.close();check(w.seconds()==1.0,"wav duration");check(std::filesystem::file_size("test.wav")==384044,"wav size");std::ifstream f("test.wav",std::ios::binary);char hdr[44];f.read(hdr,44);check(std::string(hdr,4)=="RIFF"&&std::string(hdr+8,4)=="WAVE"&&hdr[20]==3,"wav header");std::cout<<"All core checks passed\n";}
