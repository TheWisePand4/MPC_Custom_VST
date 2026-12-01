// SweetRes — port du moteur SweetRes-Lab v6 (Web Audio) en effet VST2 MPC.
// Signal: mono sum -> SVF TPT bank -> deterministic resonator sine voices -> wet HP/LP,
// mixed with attenuated dry -> bounded tanh stereo width/output. No injected noise.
// Voice architecture, chord math and DSP coefficients follow the supplied HTML;
// only Bass voice pitches are transposed down 12 semitones.
#include "mpc_plugin.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace {
constexpr float PI=3.14159265358979323846f;
constexpr int MaxNotes=24;
constexpr int Key=4, Scale=5, Degree=6, Style=3, Depth=1, Decay=2, Out=0;
const char* NoteNames[12]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
const int* scaleSteps(int i,int& n) {
 static const int chrom[]={0,1,2,3,4,5,6,7,8,9,10,11};
 static const int major[]={0,2,4,5,7,9,11}, minor[]={0,2,3,5,7,8,10};
 static const int harmonic[]={0,2,3,5,7,8,11}, melodic[]={0,2,3,5,7,9,11};
 static const int dorian[]={0,2,3,5,7,9,10}, phrygian[]={0,1,3,5,7,8,10};
 static const int lydian[]={0,2,4,6,7,9,11}, mixolydian[]={0,2,4,5,7,9,10};
 static const int locrian[]={0,1,3,5,6,8,10}, majpent[]={0,2,4,7,9}, minpent[]={0,3,5,7,10};
 static const int blues[]={0,3,5,6,7,10}, whole[]={0,2,4,6,8,10}, dim[]={0,1,3,4,6,7,9,10}, hungarian[]={0,2,3,6,7,8,11};
 switch(i){case 0:n=12;return chrom;case 1:n=7;return major;case 2:n=7;return minor;case 3:n=7;return harmonic;case 4:n=7;return melodic;case 5:n=7;return dorian;case 6:n=7;return phrygian;case 7:n=7;return lydian;case 8:n=7;return mixolydian;case 9:n=7;return locrian;case 10:n=5;return majpent;case 11:n=5;return minpent;case 12:n=6;return blues;case 13:n=6;return whole;case 14:n=8;return dim;default:n=7;return hungarian;}
}
struct VoiceDef {int role,di,oct;float weight,q;}; // role: root=0,third=1,fifth=2,seventh=3,octave=4,fourth=5,tritone=6
struct StyleDef {float tilt,sat,detune,modDepth,modRate,brightness,attack;const VoiceDef* voices;int count;};
#define V(role,di,oct,w,q) VoiceDef{role,di,oct,w,q}
static const VoiceDef crystal[]={V(0,0,-1,.48f,1),V(0,0,0,.38f,1),V(1,1,0,.8f,1.35f),V(2,2,0,.58f,1.05f),V(3,3,0,.52f,1.45f),V(4,0,1,.48f,1.5f),V(4,1,2,.30f,1.65f),V(4,2,2,.27f,1.55f),V(4,3,2,.24f,1.6f)};
static const VoiceDef demonic[]={V(0,0,-2,1,1.55f),V(2,2,-1,.78f,1.35f),V(1,1,-1,.62f,1.25f),V(6,-1,-1,.28f,1.5f),V(0,0,0,.62f,1.4f),V(2,2,0,.42f,1.25f)};
static const VoiceDef bass[]={V(0,0,0,1,1.45f),V(0,0,1,.72f,1.25f),V(2,2,0,.16f,.85f)};
static const VoiceDef synth[]={V(0,0,-1,.78f,1),V(0,0,0,.55f,1),V(1,1,0,.72f,1.18f),V(2,2,0,.62f,1.05f),V(3,3,0,.48f,1.08f),V(4,0,1,.25f,.95f)};
static const VoiceDef soft[]={V(0,0,-1,.72f,.72f),V(0,0,0,.45f,.72f),V(1,1,0,.62f,.76f),V(2,2,0,.54f,.72f),V(3,3,0,.38f,.70f)};
static const VoiceDef glass[]={V(1,1,1,.62f,1.7f),V(3,3,1,.60f,1.8f),V(4,0,2,.44f,1.9f),V(4,1,2,.42f,1.85f),V(4,2,2,.40f,1.8f),V(4,3,2,.38f,1.85f)};
static const VoiceDef choir[]={V(0,0,-1,.54f,1),V(0,0,0,.4f,1),V(5,-1,0,.62f,1.35f),V(2,2,0,.68f,1.4f),V(4,0,1,.48f,1.05f),V(2,2,1,.36f,1.25f),V(5,-1,1,.32f,1.3f)};
static const VoiceDef pluck[]={V(0,0,0,.60f,.90f),V(1,1,0,.80f,1.5f),V(2,2,0,.48f,.95f),V(3,3,1,.55f,1.55f)};
static const VoiceDef organ[]={V(0,0,-1,.82f,1),V(2,2,-1,.62f,1),V(4,0,0,.65f,1.05f),V(2,2,0,.44f,1),V(4,0,1,.34f,.95f)};
static const VoiceDef drone[]={V(0,0,-2,.72f,1.05f),V(2,2,-2,.52f,1.1f),V(4,0,-1,.55f,1.25f),V(4,2,0,.46f,1.35f),V(4,0,1,.38f,1.5f),V(4,2,2,.27f,1.6f)};
static const StyleDef styles[]={
 {1.25f,.12f,.22f,.12f,.18f,.92f,.004f,crystal,9},{.68f,.28f,8,.35f,.31f,.45f,.002f,demonic,6},
 {.54f,.10f,.25f,.08f,.12f,.30f,.003f,bass,3},{1,.12f,2.5f,.42f,.34f,.62f,.004f,synth,6},
 {.78f,.035f,.08f,.04f,.15f,.34f,.014f,soft,5},{1.34f,.10f,.28f,.08f,.22f,1,.0015f,glass,6},
 {.94f,.08f,3.5f,.5f,.22f,.60f,.012f,choir,7},{.88f,.14f,.4f,.1f,.2f,.73f,.001f,pluck,4},
 {.82f,.055f,0,.03f,.1f,.58f,.003f,organ,5},{.8f,.08f,.7f,.55f,.08f,.48f,.02f,drone,6}};
struct Note {int midi,oct;float weight,q;};
struct Resonator {float a1=0,a2=0,a3=0,k=0,g=0,ic1=0,ic2=0,base=0,phase=0,env=0,weight=0,qMul=1,q=1;int oct=0,index=0;};
inline float finite(float x){return std::isfinite(x)?x:0.0f;}
inline float clampf(float x,float a,float b){return std::max(a,std::min(b,x));}
}
class SweetRes final:public mpc::Plugin {
public:
 enum {Output=0,DepthP=1,DecayP=2,StyleP=3,KeyP=4,ScaleP=5,DegreeP=6,
 QMax=7,QMin,MaxRes,OctLow,OctHigh,Saturation,Damping,Width,Detune,ModDepth,ModRate,
 StyleTilt,StyleSaturation,StyleDetune,StyleModDepth,StyleModRate,StyleBrightness,
 WetCurve,QMidBoost,MakeupGain,ResInputGain,WetGain,StyleLevel,ResSaturation,DecayTime};
 static mpc::PluginInfo info(){mpc::PluginInfo x;x.name="SweetRes";x.vendor="Math&";x.uniqueId=MPC_FOURCC('M','t','S','r');x.version=1000;x.isInstrument=false;x.numInputs=2;x.numOutputs=2;x.tailSamples=1;return x;}
 SweetRes():mpc::Plugin(info()){
  addParam(mpc::floatParam("outputGain","Output",0,200,43,"%",0));
  addParam(mpc::floatParam("depth","Depth",0,100,78,"%",0));
  addParam(mpc::floatParam("decay","Decay",0,100,19,"%",0));
  addParam(mpc::choiceParam("style","Style",{"Crystal","Demonic","Bass","Synth","Soft","Glass","Choir","Pluck","Organ","Drone"},2));
  addParam(mpc::choiceParam("key","Key",{"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"},9));
  addParam(mpc::choiceParam("scale","Scale",{"Chromatic","Major","Natural Minor","Harmonic Minor","Melodic Minor","Dorian","Phrygian","Lydian","Mixolydian","Locrian","Major Pentatonic","Minor Pentatonic","Blues","Whole Tone","Diminished","Hungarian Minor"},7));
  addParam(mpc::choiceParam("degree","Degree",{"I","II","III","IV","V","VI","VII"},4));
  addParam(mpc::floatParam("qMax","Q Max",8,155,129,"Q",0));
  addParam(mpc::floatParam("qMin","Q Min",.5f,8,3.9f,"Q",1));
  addParam(mpc::intParam("maxRes","Max Res",4,24,16));
  addParam(mpc::intParam("octLow","Oct Low",-3,1,0));
  addParam(mpc::intParam("octHigh","Oct High",0,4,2));
  addParam(mpc::floatParam("saturation","Saturation",0,100,0,"%",0));
  addParam(mpc::floatParam("damping","Damping",0,100,78,"%",0));
  addParam(mpc::floatParam("width","Width",0,100,53,"%",0));
  addParam(mpc::floatParam("detune","Detune",0,20,7.8f,"ct",1));
  addParam(mpc::floatParam("modDepth","Mod Depth",0,100,27,"%",0));
  addParam(mpc::floatParam("modRate","Mod Rate",.05f,5,1.38f,"Hz",2));
  addParam(mpc::floatParam("styleTilt","Style Tilt",.2f,1.8f,.68f,"x",2));
  addParam(mpc::floatParam("styleSaturation","Style Sat",0,100,76,"%",0));
  addParam(mpc::floatParam("styleDetune","Style Detune",0,12,8,"ct",1));
  addParam(mpc::floatParam("styleModDepth","Style Mod",0,100,35,"%",0));
  addParam(mpc::floatParam("styleModRate","Style Rate",.05f,3,.31f,"x",2));
  addParam(mpc::floatParam("styleBrightness","Brightness",0,100,45,"%",0));
  addParam(mpc::floatParam("wetCurve","Wet Curve",.25f,1.5f,1.43f,"x",2));
  addParam(mpc::floatParam("qMidBoost","Q Mid Boost",.5f,3,1.82f,"x",2));
  addParam(mpc::floatParam("makeupGain","Makeup",0,12,1.45f,"x",2));
  addParam(mpc::floatParam("resInputGain","Res Input",50,300,300,"%",0));
  addParam(mpc::floatParam("wetGain","Wet Gain",0,200,200,"%",0));
  addParam(mpc::floatParam("styleLevel","Style Level",0,200,100,"%",0));
  addParam(mpc::floatParam("resSaturation","Res Sat",0,100,12,"%",0));
  addParam(mpc::floatParam("decayTime","Decay Time",10,200,97,"%",0));
 }
 void prepare(double sr,int) override {sr_=std::max(8000.0,sr);configure();}
 void reset() override {sampleCount_=0;prevX_=hpX_=hpY_=lpY_=0;for(auto&f:filters_){f.ic1=f.ic2=f.phase=f.env=0;}}
 void process(mpc::ProcessContext& c) override {
  if(c.numFrames<=0||!c.outputs||c.numOutputs<1)return;configure();
  const float* inL=c.inputs&&c.numInputs>0?c.inputs[0]:nullptr;const float* inR=c.inputs&&c.numInputs>1?c.inputs[1]:inL;
  float* outL=c.outputs[0];float* outR=c.numOutputs>1?c.outputs[1]:outL;const float sr=(float)sr_;
  for(int i=0;i<c.numFrames;++i){float l=inL?finite(inL[i]):0.0f,r=inR?finite(inR[i]):l,x=(l+r)*.5f;const float t=(float)(sampleCount_++)/sr;float wetSum=0;
   for(int j=0;j<count_;++j){Resonator&f=filters_[j];float v3=x*resInputGain_-f.ic2,v1=f.a1*f.ic1+f.a2*v3,v2=f.ic2+f.a2*f.ic1+f.a3*v3;f.ic1=2*v1-f.ic1;f.ic2=2*v2-f.ic2;float mag=std::fabs(finite(v1)),coef=mag>f.env?attackCoeff_:releaseCoeff_;f.env=coef*f.env+(1-coef)*mag;if(!std::isfinite(f.env))f.env=0;
    float mod=modDepth_*std::sin(2*PI*modRate_*t+f.index*1.71f);float freq=clampf(f.base*std::pow(2.0f,(std::sin(f.index*15.73f)*detune_+mod)/1200.0f),20.0f,sr*.225f);f.phase+=2*PI*freq/sr;if(f.phase>=2*PI)f.phase-=2*PI;int oct=std::max(-3,std::min(4,f.oct));float tone=std::pow(std::max(.15f,1-.55f*brightness_),std::max(0,oct+1));float qComp=std::sqrt(qMin_/std::max(qMin_,f.q));wetSum+=std::sin(f.phase)*f.env*f.weight*qComp*std::pow(tilt_,(float)oct)*tone;
   }
   float tonal=wetSum/norm_;float styleSat=std::min(.76f,std::max(0.0f,styleSat_*.01f)),sat=std::min(1.0f,std::max(0.0f,saturation_*.01f));tonal=std::tanh(tonal*(1+styleSat*.10f+resSat_*.5f))/(1+styleSat*.02f+resSat_*.1f);float transient=(x-prevX_)*.12f;prevX_=x;float wet=(tonal+transient)*std::min(1.25f,makeup_)*mix_*.42f*wetGain_*styleLevel_*std::sqrt(std::log(1000.0f))*(.5f+.5f*decay_);float hp=hpA_*(hpY_+wet-hpX_);hpX_=wet;hpY_=hp;lpY_=(1-lpA_)*hp+lpA_*lpY_;float wf=finite(lpY_);float dry=l*dryGain_;float mono=(dry+wf)*gain_;mono=std::tanh(mono*(1+sat*.15f))/(1+sat*.04f);mono=.98f*std::tanh(mono/.98f);float side=(l-r)*.5f*width_*.18f*(1-depth_);float left=.98f*std::tanh((mono+side)/.98f),right=.98f*std::tanh((mono-side)/.98f);if(outL)outL[i]=finite(left);if(outR&&outR!=outL)outR[i]=finite(right);
  }
 }
 bool formatValue(int i,float v,std::string& out) override {char b[24];if(i==DecayP){std::snprintf(b,sizeof b,"%.2f s",3*std::max(0.0f,std::min(100.0f,v))/100);out=b;return true;}if(i==KeyP){int k=clampf(std::round(v),0,11);out=NoteNames[k];return true;}if(i==Output){std::snprintf(b,sizeof b,"%.0f%%",v);out=b;return true;}if(i==StyleP){const int k=clampf(std::round(v),0,9);out=styles[k].voices==bass?"Bass":(k==0?"Crystal":k==1?"Demonic":k==3?"Synth":k==4?"Soft":k==5?"Glass":k==6?"Choir":k==7?"Pluck":k==8?"Organ":"Drone");return true;}if(i==QMax){std::snprintf(b,sizeof b,"%.0fQ",v);out=b;return true;}if(i==ScaleP){const int k=clampf(std::round(v),0,15);const char* names[]={"Chrom","Major","NatMin","HarmMin","MelMin","Dorian","Phryg","Lydian","Mixol","Locrian","MajPent","MinPent","Blues","Whole","Dimin","HungMin"};out=names[k];return true;}if(i==DepthP){std::snprintf(b,sizeof b,"%.0f%%",v);out=b;return true;}return false;}
private:
 int buildNotes(std::array<Note,MaxNotes>& out) const {
  int nscale=0;const int* sc=scaleSteps(getInt(ScaleP),nscale);int root=(int)getInt(KeyP),deg=(int)getInt(DegreeP),st=(int)getInt(StyleP);const StyleDef& profile=styles[st];int lo=(int)std::lround(get(OctLow)),hi=(int)std::lround(get(OctHigh)),maxRes=std::max(1,std::min(MaxNotes,getInt(MaxRes)));int steps[4]{};for(int i=0;i<4;++i){int pos=deg+i*2;steps[i]=sc[pos%nscale]+12*(pos/nscale);}int total=0;
  for(int v=0;v<profile.count&&total<MaxNotes;++v){const VoiceDef&d=profile.voices[v];if(d.oct<lo||d.oct>hi)continue;int semi=d.di<0?(d.role==5?5:6):steps[d.di];int midi=48+root+semi+12*d.oct;int oct=d.oct;if(st==2){midi-=12;--oct;}if(midi<24||midi>108)continue;bool dup=false;for(int z=0;z<total;++z)if(out[z].midi==midi)dup=true;if(dup)continue;out[total]={midi,oct,d.weight,d.q};++total;}
  return std::min(total,maxRes);
 }
 void configure(){
  const int st=std::max(0,std::min(9,getInt(StyleP)));const StyleDef&s=styles[st],&base=styles[1];const float depth=clampf(get(DepthP)*.01f,0,1),decay=clampf(get(DecayP)*.01f,0,1);float qmin=std::max(.5f,get(QMin)),qmax=std::min(155.0f,std::max(qmin,get(QMax)));float decayScale=.25f+.75f*decay,curve=clampf(get(WetCurve),.25f,1.5f),boost=clampf(get(QMidBoost),.5f,3);float qprogress=1-std::pow(1-depth,boost);Q_=std::min(qmax,std::max(qmin,qmin+(qmax-qmin)*qprogress*decayScale));mix_=std::sin(std::pow(depth,curve)*PI*.5f);dryGain_=1-depth;decay_=decay;makeup_=std::min(2.0f,std::max(0.0f,get(MakeupGain)));gain_=std::min(2.0f,std::max(0.0f,get(Output)*.01f));resInputGain_=clampf(get(ResInputGain)*.01f,.5f,3);wetGain_=clampf(get(WetGain)*.01f,0,2);styleLevel_=clampf(get(StyleLevel)*.01f,0,2);resSat_=clampf(get(ResSaturation)*.01f,0,1);saturation_=get(Saturation);width_=clampf(get(Width)*.01f,0,1);depth_=depth;detune_=clampf(get(Detune)+std::max(0.0f,get(StyleDetune)+(s.detune-base.detune)),0,30);modDepth_=clampf(get(ModDepth)*.01f*std::max(0.0f,get(StyleModDepth)+(s.modDepth-base.modDepth)*100)*.01f*12,0,8);modRate_=clampf(get(ModRate)*std::max(.0f,get(StyleModRate)*(s.modRate/base.modRate))*4,.05f,5);tilt_=clampf(get(StyleTilt)*(s.tilt/base.tilt),.2f,1.8f);brightness_=clampf((get(StyleBrightness)+(s.brightness-base.brightness)*100)*.01f,0,1);styleSat_=clampf(get(StyleSaturation)+(s.sat-base.sat)*100,0,100);qMin_=qmin;float tau=std::max(1.0f/(float)sr_,3*decay*std::max(.1f,std::min(1.0f,1.0f))*std::max(.1f,std::min(2.0f,get(DecayTime)*.01f)));releaseTau_=tau;attackCoeff_=std::exp(-1.0f/(float(sr_)*std::max(.0005f,std::min(.05f,s.attack))));releaseCoeff_=std::exp(-1.0f/(float(sr_)*releaseTau_));hpA_=std::exp(-2*PI*30/(float)sr_);float lpHz=std::min(14000.0f,(float)sr_*.44f);lpA_=std::exp(-2*PI*lpHz/(float)sr_);
  std::array<Note,MaxNotes> ns{};count_=buildNotes(ns);norm_=0;for(int i=0;i<count_;++i){const Note&n=ns[i];float freq=440*std::pow(2.0f,(n.midi-69)/12.0f);freq=clampf(freq,20,(float)sr_*.225f);float det=std::sin(i*15.73f)*detune_,center=freq*std::pow(2.0f,det/1200);float g=std::tan(PI*center/(float)sr_),voiceQ=clampf(Q_*n.q,qmin,qmax),k=1/std::min(155.0f,std::max(.5f,voiceQ)),a1=1/(1+g*(g+k)),a2=g*a1,a3=g*a2;Resonator&f=filters_[i];f.a1=a1;f.a2=a2;f.a3=a3;f.k=k;f.g=g;f.base=freq;f.weight=n.weight;f.qMul=n.q;f.q=voiceQ;f.oct=n.oct;f.index=i;norm_+=std::fabs(f.weight)*std::sqrt(std::max(1.0f,f.q/std::max(1.0f,qmin)));}if(norm_<=0)norm_=1;
 }
 double sr_=44100;std::array<Resonator,MaxNotes> filters_{};int count_=0;uint64_t sampleCount_=0;float Q_=1,qMin_=3.9f,styleSat_=76, mix_=0,dryGain_=1,makeup_=1,gain_=.43f,decay_=.19f,resInputGain_=3,wetGain_=2,styleLevel_=1,resSat_=.12f,saturation_=0,width_=.53f,depth_=.78f,detune_=0,modDepth_=0,modRate_=.25f,tilt_=1,brightness_=.45f,releaseTau_=1,attackCoeff_=0,releaseCoeff_=0,hpA_=0,lpA_=0,norm_=1,prevX_=0,hpX_=0,hpY_=0,lpY_=0;
};
MPC_PLUGIN_ENTRY(SweetRes)
