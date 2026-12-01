// ShimmerVerb — 12-line modulated FDN, Hadamard diffusion, dual-grain shimmer.
// Fresh implementation based on the supplied ShimmerVerb Lab v2 specification;
// the shimmer return is bounded, low-cut and RT60-compensated per delay line.
#include "mpc_plugin.h"
#include "dsp/smoother.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {
constexpr float kPi=3.14159265358979323846f;
constexpr int N=12, Stages=3, WinN=1024;
struct LP { float z=0; float run(float x,float a){z+=a*(x-z); if(std::fabs(z)<1e-20f)z=0; return z;} void reset(){z=0;} };
struct Line { std::vector<float> b; int p=0,len=1; float lp=0, low=0; double phase=0, rate=0; };
struct Diff { std::vector<float> b; int p=0; };
inline float finite(float x){return std::isfinite(x)?x:0.0f;}
inline float clip(float x){x=finite(x);return x/(1.0f+0.22f*std::fabs(x));}
inline float coef(float hz,float sr){return 1.0f-std::exp(-2.0f*kPi*std::min(hz,sr*.45f)/sr);}
}
class ShimmerVerb final: public mpc::Plugin {
public:
 enum {Decay,Tone,Mix,Style,Density,Reverse,Count};
 static mpc::PluginInfo makeInfo(){mpc::PluginInfo i;i.name="ShimmerVerb";i.vendor="Math&";i.uniqueId=MPC_FOURCC('M','t','S','v');i.version=1000;i.isInstrument=false;i.numInputs=2;i.numOutputs=2;i.tailSamples=1;return i;}
 ShimmerVerb():mpc::Plugin(makeInfo()){
  addParam(mpc::floatParam("decay","Decay",0.0f,10.0f,6.7f,"s",1));
  addParam(mpc::floatParam("tone","Tone",0.0f,100.0f,50.0f,"%",0));
  addParam(mpc::floatParam("mix","Mix",0.0f,100.0f,58.0f,"%",0));
  addParam(mpc::choiceParam("style","Style",{"Oct Up","Up+5th","Soft Up","Oct Down","Down+5th"},0));
  addParam(mpc::floatParam("density","Density",0.0f,100.0f,50.0f,"%",0));
  addParam(mpc::boolParam("reverse","Reverse",false));
 }
 void prepare(double sr,int) override {
  sr_=std::max(8000.0,sr);
  const double base[N]={41.1,47.3,53.9,61.7,71.9,83.7,97.1,109.3,127.1,139.9,151.1,167.9};
  for(int c=0;c<2;++c){
   for(int j=0;j<N;++j){auto &l=lines_[c][j];l.len=std::max(8,(int)std::lround(base[j]*sr_/1000.0));l.b.assign((size_t)l.len+8,0);l.p=0;l.phase=(j*2.399+c*.31);l.rate=.26*(.8+.4*((j*37%17)/16.0));}
   for(int s=0;s<Stages;++s)for(int j=0;j<N;++j){const int seed=(j*37+s*53+c*19+17)%97;const int d=std::max(4,(int)std::lround((1.1+seed/97.0*(9.0+s*1.5))*sr_/1000.0));diff_[c][s][j].b.assign((size_t)d,0);diff_[c][s][j].p=0;}
   pitch_[c].assign((size_t)std::ceil(sr_*1.2),0);ringP_[c]=0;pre_[c].reset();airLP_[c].reset();airSplit_[c].reset();
   wetLow_[c]=0; loopLow_[c].fill(0); dcX_[c]=dcY_[c]=0;
  }
  for(int i=0;i<WinN;++i){float p=(float)i/(WinN-1);window_[i]=.5f-.5f*std::cos(2*kPi*p);}
  decay_.setTime(50,sr_);tone_.setTime(20,sr_);mix_.setTime(20,sr_);density_.setTime(30,sr_);reset();
 }
 void reset() override {
  for(int c=0;c<2;++c){for(auto &l:lines_[c]){std::fill(l.b.begin(),l.b.end(),0);l.p=0;l.lp=l.low=0;}for(auto &stage:diff_[c])for(auto &d:stage){std::fill(d.b.begin(),d.b.end(),0);d.p=0;}std::fill(pitch_[c].begin(),pitch_[c].end(),0);ringP_[c]=0;pre_[c].reset();airLP_[c].reset();airSplit_[c].reset();wetLow_[c]=dcX_[c]=dcY_[c]=0;}
  phaseClock_=0;for(int c=0;c<2;++c)grainClock_[c]=0;phaseClock_=detunePhase_=0;
  decay_.snap(get(Decay));tone_.snap(get(Tone));mix_.snap(get(Mix)*.01f);density_.snap(get(Density)*.01f);
 }
 void process(mpc::ProcessContext& x) override {
  if(x.numFrames<=0||!x.outputs||x.numOutputs<1)return;
  decay_.setTarget(get(Decay));tone_.setTarget(get(Tone));mix_.setTarget(get(Mix)*.01f);density_.setTarget(get(Density)*.01f);
  int style=mpc::clamp(getInt(Style),0,4);bool reverse=getBool(Reverse);
  const float* inL=(x.inputs&&x.numInputs>0)?x.inputs[0]:nullptr;const float* inR=(x.inputs&&x.numInputs>1)?x.inputs[1]:inL;
  float* outL=x.outputs[0];float* outR=x.numOutputs>1?x.outputs[1]:outL;const float sr=(float)sr_;
  for(int n=0;n<x.numFrames;++n){
   float dry[2]={inL?finite(inL[n]):0,inR?finite(inR[n]):0};float dcy=std::max(.3f,decay_.process()),tone=tone_.process()/100,amt=mix_.process(),den=density_.process();
   float dampHz=std::max(500.0f,std::min(sr*.45f,8500.0f*std::pow(2.0f,(tone-.5f)*2.0f)));
   float dampA=coef(dampHz,sr), diffusion=.73f+(den-.5f)*.30f;diffusion=std::max(.0f,std::min(.95f,diffusion));
   float shelfDb=.6f+(tone-.5f)*6.0f;float shelf=std::pow(10.0f,std::max(-3.0f,std::min(9.0f,shelfDb))/20.0f);
   float wet[2]={},shiftedOut[2]={};
   for(int c=0;c<2;++c){float other=dry[1-c],feed=dry[c]*(1-.18f)+other*.18f;float vec[N],tmp[N],sum=0;
    // Modulated delay taps, feedback damping, shelf and low-band decay protection.
    for(int j=0;j<N;++j){Line& l=lines_[c][j];float mod=.0009f*sr*std::sin((float)l.phase);float pos=(float)l.p-l.len+mod;while(pos<0)pos+=l.b.size();while(pos>=l.b.size())pos-=l.b.size();int pi=(int)pos;float t=pos-pi;float raw=l.b[pi]*(1-t)+l.b[(pi+1)%l.b.size()]*t;
     l.lp+=dampA*(raw-l.lp);l.low+=coef(2400,sr)*(l.lp-l.low);float shaped=l.low+(l.lp-l.low)*shelf;vec[j]=finite(shaped);sum+=vec[j];l.phase+=2*kPi*l.rate/sr;if(l.phase>2*kPi)l.phase-=2*kPi;
    }
    // 3-stage, normalized butterfly Hadamard for the specified 12-line network.
    for(int s=0;s<Stages;++s){for(int j=0;j<N;++j){Diff&q=diff_[c][s][j];tmp[j]=q.b[(q.p+1)%q.b.size()];q.b[q.p]=vec[j];if(++q.p>=(int)q.b.size())q.p=0;}int stride=1<<s;for(int j=0;j<N;++j){int k=j^stride;if(k<N&&j<k){float a=tmp[j],b=tmp[k];constexpr float q=.70710678118f;tmp[j]=(a+b)*q;tmp[k]=(a-b)*q;}}for(int j=0;j<N;++j)vec[j]=tmp[j];}
    const float network=sum*0.28867513459f; // sum/sqrt(12)
    float shifted=shift(c,network,style,reverse);shiftedOut[c]=shifted;
    float shimmerLevel=std::min(.31f,.65f*den)*std::pow(1.0f+dcy/12.0f,-.30f);
    float feedbackCeil=.985f/(1.0f+shimmerLevel);
    float inj=feed*(1.0f-diffusion*.35f)/std::sqrt((float)N);
    // Each line uses its own RT60 coefficient; 0.99x loop trim is preserved.
    for(int j=0;j<N;++j){Line& l=lines_[c][j];float rt=std::exp(-6.9078f*((float)l.len/sr)/dcy)*(.88f+.12f*diffusion)*.99f;rt=std::min(rt,feedbackCeil);
     float low=l.low, high=vec[j]-low;float bassTrim=low*.62f+high;float hp=bassTrim; // LP-derived low-band reduction; explicit 110-Hz HP below.
     float hpA=coef(110,sr);float lowCutState=loopLow_[c][j];lowCutState+=hpA*(hp-lowCutState);loopLow_[c][j]=lowCutState;hp-=lowCutState;
     float shimmerIn=shifted*shimmerLevel*rt;float v=inj+hp*rt+shimmerIn/std::sqrt((float)N);l.b[l.p]=clip(v);if(++l.p>=(int)l.b.size())l.p=0;
    }
    // Post-loop cut/air treatment: dry remains untouched.
    float hpA=coef(95,sr);wetLow_[c]+=hpA*(network-wetLow_[c]);wet[c]=network-wetLow_[c];
    pitch_[c][ringP_[c]]=finite(pre_[c].run(wet[c],coef(8900,sr)));if(++ringP_[c]>=(int)pitch_[c].size())ringP_[c]=0;
   }
   float mid=.5f*(wet[0]+wet[1]),side=.5f*(wet[0]-wet[1])*1.12f;
   for(int c=0;c<2;++c){float sh=shiftedOut[c];float shiftedAir=airLP_[c].run(sh,coef(5800,sr));float airLow=airSplit_[c].run(shiftedAir,coef(2400,sr));float air=airLow+(shiftedAir-airLow)*std::pow(10.0f,5.0f/20.0f);float w=(c==0?mid+side:mid-side)+air*(.10f+.25f*den);float y=w-dcX_[c]+.995f*dcY_[c];dcX_[c]=w;dcY_[c]=std::fabs(y)<1e-20f?0:y;float o=std::tanh(finite(dry[c]*(1-amt)+y*amt));if(c==0)outL[n]=o;else if(outR!=outL)outR[n]=o;}
   phaseClock_+=.26f/sr;if(phaseClock_>=1)phaseClock_-=1;detunePhase_+=2*kPi*6.0f/sr;if(detunePhase_>=2*kPi)detunePhase_-=2*kPi;
  }
 }
 bool formatValue(int i,float v,std::string& out) override {
  if(i==Decay){char b[20];std::snprintf(b,sizeof b,"%.1f s",std::max(0.0,(double)v));out=b;return true;}
  if(i==Tone||i==Mix||i==Density){char b[16];std::snprintf(b,sizeof b,"%.0f%%",(double)v);out=b;return true;}
  return false;
 }
private:
 float read(float pos,const std::vector<float>&b)const{int sz=b.size();while(pos<0)pos+=sz;while(pos>=sz)pos-=sz;int i=(int)pos;float t=pos-i;float a=b[(i+sz-1)%sz],q=b[i],r=b[(i+1)%sz],s=b[(i+2)%sz];return q+.5f*t*(r-a+t*(2*a-5*q+4*r-s+t*(3*(q-r)+s-a)));}
 float win(float p)const{p-=std::floor(p);float z=p*(WinN-1);int i=(int)z,j=std::min(i+1,WinN-1);return window_[i]+(window_[j]-window_[i])*(z-i);}
 float pitchAt(int c,float semis,bool reverse){const auto&b=pitch_[c];if(b.empty())return 0;float ratio=std::pow(2.0f,semis/12.0f),fade=(float)std::max(32,(int)(.099f*sr_)),span=std::max(8.0f,fade*std::fabs(ratio-1.0f));float phase=grainClock_[c],sum=0,norm=0;
  for(int g=0;g<2;++g){float p=phase+.5f*g;p-=std::floor(p);float lag=std::min((float)sr_*.012f,std::max((float)sr_*.002f,6.0f));float trajectory=(ratio>=1.0f)?1.0f-p:p;if(reverse)trajectory=1.0f-trajectory;float delay=lag+span*trajectory;float w=win(p);sum+=read((float)ringP_[c]-delay,b)*w;norm+=w;}
  return norm>1e-4f?sum/norm:0;
 }
 float shift(int c,float /*x*/,int style,bool reverse){float detune=(style==2)?std::sin(detunePhase_)*.14f:0.0f;const float styles[5][2]={{12,12},{19,19},{12,12},{-12,-12},{-12,-19}};float a=styles[style][0]+detune,b=styles[style][1]-detune;float out=.5f*(pitchAt(c,a,reverse)+pitchAt(c,b,reverse));grainClock_[c]+=(float)(1.0/(.099*sr_));if(grainClock_[c]>=1)grainClock_[c]-=1;return finite(out)*.7071f;}
 double sr_=44100;std::array<std::array<Line,N>,2> lines_{};std::array<std::array<std::array<Diff,N>,Stages>,2> diff_{};
 std::array<std::vector<float>,2> pitch_{};std::array<int,2> ringP_{};std::array<std::array<float,N>,2> loopLow_{};std::array<float,WinN> window_{};
 std::array<LP,2> pre_{},airLP_{},airSplit_{};std::array<float,2> wetLow_{},dcX_{},dcY_{},grainClock_{};float phaseClock_=0,detunePhase_=0;
 mpc::dsp::Smoother decay_,tone_,mix_,density_;
};
MPC_PLUGIN_ENTRY(ShimmerVerb)
