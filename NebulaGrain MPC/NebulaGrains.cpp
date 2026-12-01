// Nebula Grains: real-time stereo granular texture processor inspired by Clouds.
// Audio is written to a preallocated circular buffer; grains use interpolated reads,
// triangular/power windows, density jitter, feedback and a small four-line reverb.
// No allocation, locking, or I/O occurs in process().
#include "mpc_plugin.h"
#include <algorithm>
#include <cmath>
#include <vector>

class NebulaGrains final : public mpc::Plugin {
public:
    enum P { kOutput, kPosition, kSize, kPitch, kDensity, kTexture, kBlend,
             kSpread, kFeedback, kReverb, kFreeze, kQuality, kCount };
    struct Grain { double pos=0.0; float age=0, length=1, rate=1, pan=0, shape=0; bool active=false; };
    static constexpr int kMaxGrains=64;
    static mpc::PluginInfo info() {
        mpc::PluginInfo i; i.name="Nebula Grains"; i.vendor="MPC SDK Examples";
        i.uniqueId=MPC_FOURCC('N','b','G','r'); i.version=1200; i.isInstrument=false;
        i.numInputs=2; i.numOutputs=2; i.tailSamples=0; return i;
    }
    NebulaGrains():mpc::Plugin(info()) {
        using namespace mpc;
        addParam(floatParam("output","Output",0,100,100,"%",0));
        addParam(floatParam("position","Position",0,1,0.05f,"",3));
        addParam(logParam("size","Size",20,600,180,"ms",0));
        addParam(intParam("pitch","Pitch",-24,24,0,"st"));
        addParam(floatParam("density","Density",2,60,28,"g/s",0));
        addParam(floatParam("texture","Texture",0,100,42,"%",0));
        addParam(floatParam("blend","Mix",0,100,74,"%",0));
        addParam(floatParam("spread","Spread",0,100,58,"%",0));
        addParam(floatParam("feedback","Feedback",0,95,12,"%",0));
        addParam(floatParam("reverb","Reverb",0,100,20,"%",0));
        addParam(boolParam("freeze","Freeze",false));
        addParam(boolParam("quality","Low CPU",false));
        addProgram("Nebula Init", {100,0.05f,180,0,28,42,74,58,12,20,0,0});
        addProgram("Frozen Cloud", {100,0.18f,320,0,24,72,78,72,0,42,0,0});
        addProgram("Bright Dust", {100,0.08f,95,7,38,28,58,48,8,10,0,0});
        addProgram("Deep Drift", {100,0.12f,460,-7,20,58,78,80,18,46,0,0});
        addProgram("Wide Shards", {100,0.15f,145,12,32,84,70,100,10,28,0,0});
        addProgram("Soft Haze", {100,0.10f,260,-2,20,38,68,48,6,55,0,0});
        addProgram("Granular Echo", {100,0.09f,210,5,26,58,72,68,28,24,0,0});
        addProgram("Micro Rain", {100,0.05f,42,0,54,24,60,30,4,8,0,1});
    }
    void prepare(double sr,int) override {
        sr_=sr>8000?sr:44100.0;
        ringSize_=static_cast<size_t>(sr_*2.0);
        ringL_.assign(ringSize_,0.0f); ringR_.assign(ringSize_,0.0f);
        const int ms[4]={29,37,43,53};
        for(int i=0;i<4;++i){ revSize_[i]=std::max(8,static_cast<int>(sr_*ms[i]/1000.0)); rev_[i].assign((size_t)revSize_[i],0.0f); revPos_[i]=0; }
        write_=0; spawnCountdown_=0; rng_=0x13579bdu; for(auto&g:grains_)g.active=false;
        smoothBlend_=get(kBlend)*0.01f; smoothFb_=get(kFeedback)*0.01f; smoothPositionSamples_=positionSamples(get(kPosition),120.0,sr_);
    }
    void reset() override {
        std::fill(ringL_.begin(),ringL_.end(),0.0f); std::fill(ringR_.begin(),ringR_.end(),0.0f);
        for(int c=0;c<4;++c){std::fill(rev_[c].begin(),rev_[c].end(),0.0f);revPos_[c]=0;}
        write_=0; spawnCountdown_=0; for(auto&g:grains_)g.active=false;
    }
    void process(mpc::ProcessContext& c) override {
        if(ringSize_<4 || c.numFrames<=0) return;
        const float posCtl=get(kPosition), sizeMs=get(kSize);
        const float pitch=std::max(-24.0f,std::min(24.0f,std::round(get(kPitch))));
        const double bpm=(c.transport.tempoValid && std::isfinite(c.transport.bpm) && c.transport.bpm>0.0) ? c.transport.bpm : 120.0;
        const float targetPositionSamples=positionSamples(posCtl,bpm,sr_);
        const float density=get(kDensity), texture=get(kTexture)*0.01f;
        const float spread=get(kSpread)*0.01f, targetFb=get(kFeedback)*0.01f;
        const float targetBlend=get(kBlend)*0.01f, revAmt=get(kReverb)*0.01f;
        const float outGain=get(kOutput)*0.01f; const bool frozen=getBool(kFreeze), low=getBool(kQuality);
        const float grainSamples=std::max(16.0f,static_cast<float>(sr_*sizeMs*0.001));
        const float pitchRate=std::pow(2.0f,pitch/12.0f);
        const int maxActive=low?24:56;
        const float tick=std::max(1.0f,static_cast<float>(sr_/std::max(1.0f,density)));
        const float fbAlpha=std::min(1.0f,static_cast<float>(c.numFrames)/(0.015f*static_cast<float>(sr_)));
        const float blendAlpha=std::min(1.0f,static_cast<float>(c.numFrames)/(0.012f*static_cast<float>(sr_)));
        const float positionAlpha=1.0f-std::exp(-1.0f/(0.020f*static_cast<float>(sr_)));
        smoothFb_ += (targetFb-smoothFb_)*fbAlpha;
        smoothBlend_ += (targetBlend-smoothBlend_)*blendAlpha;
        const float* inL=c.inputs?c.inputs[0]:nullptr;
        const float* inR=c.inputs&&c.numInputs>1?c.inputs[1]:inL;
        float* outL=c.outputs?c.outputs[0]:nullptr;
        float* outR=c.outputs&&c.numOutputs>1?c.outputs[1]:outL;
        for(int n=0;n<c.numFrames;++n){
            smoothPositionSamples_ += (targetPositionSamples-smoothPositionSamples_)*positionAlpha;
            const float dryL=inL?inL[n]:0.0f, dryR=inR?inR[n]:dryL;
            if(!frozen){
                ringL_[write_%ringSize_]=bounded(dryL+feedbackTapL_*smoothFb_);
                ringR_[write_%ringSize_]=bounded(dryR+feedbackTapR_*smoothFb_);
                ++write_;
            }
            if(spawnCountdown_<=0.0f){
                int active=0; for(auto&g:grains_)if(g.active)++active;
                if(active<maxActive) spawn(grainSamples,pitchRate,smoothPositionSamples_,spread,texture);
                float jitter=(randomUnit()*2.0f-1.0f)*texture*0.20f;
                spawnCountdown_=tick*std::max(0.30f,1.0f+jitter);
            }
            spawnCountdown_-=1.0f;
            float wetL=0,wetR=0;
            for(auto&g:grains_) if(g.active){
                const float phase=g.age/g.length;
                if(phase>=1.0f){g.active=false;continue;}
                const float tri=1.0f-std::fabs(2.0f*phase-1.0f);
                const float env=tri*(1.0f-g.shape)+tri*tri*g.shape;
                const float l=read(ringL_,g.pos), r=read(ringR_,g.pos);
                const float panL=std::sqrt(std::max(0.0f,0.5f*(1.0f-g.pan)));
                const float panR=std::sqrt(std::max(0.0f,0.5f*(1.0f+g.pan)));
                wetL+=(l*panL+r*(1.0f-panL))*env*0.18f;
                wetR+=(r*panR+l*(1.0f-panR))*env*0.18f;
                g.pos+=g.rate; g.age+=1.0f;
            }
            // Four short, mutually cross-fed delay lines form a light diffuse tail.
            const float rvIn=(wetL+wetR)*0.19f;
            float taps[4];
            for(int k=0;k<4;++k){ taps[k]=rev_[k][(size_t)revPos_[k]]; }
            const float sum=(taps[0]+taps[1]+taps[2]+taps[3])*0.25f;
            for(int k=0;k<4;++k){ rev_[k][(size_t)revPos_[k]]=bounded(rvIn+(sum-taps[k])*0.55f+taps[k]*0.68f); if(++revPos_[k]>=revSize_[k])revPos_[k]=0; }
            const float reverbedL=wetL*(1.0f-revAmt*0.35f)+taps[0]*revAmt+taps[2]*revAmt*0.45f;
            const float reverbedR=wetR*(1.0f-revAmt*0.35f)+taps[1]*revAmt+taps[3]*revAmt*0.45f;
            feedbackTapL_=bounded(wetL+0.22f*(taps[0]+taps[2])); feedbackTapR_=bounded(wetR+0.22f*(taps[1]+taps[3]));
            const float mix=smoothBlend_;
            if(outL)outL[n]=bounded((dryL+(reverbedL-dryL)*mix)*outGain);
            if(outR)outR[n]=bounded((dryR+(reverbedR-dryR)*mix)*outGain);
        }
    }
protected:
    bool formatValue(int index, float plainValue, std::string& out) override {
        if (index == kPitch) {
            const int st=static_cast<int>(std::lround(plainValue));
            out=(st>0?"+":"")+std::to_string(st)+" st"; return true;
        }
        if (index == kPosition) {
            if (plainValue < 0.5f) {
                int step=static_cast<int>(std::floor(std::max(0.0f,plainValue)*20.0f));
                if(step>9) step=9; out=divisionNames()[step]; return true;
            }
            const int ms=static_cast<int>(std::lround(1.0f+(std::min(1.0f,plainValue)-0.5f)*3998.0f));
            out=std::to_string(ms)+" ms"; return true;
        }
        return false;
    }
private:
    static const char* const* divisionNames(){ static const char* names[]={"1/16","1/8T","1/8","1/8.","1/4","1/4.","1/2","1/2.","1 bar","2 bars"}; return names; }
    static double positionSamples(float position,double bpm,double sampleRate){
        static const double beats[]={0.25,1.0/3.0,0.5,0.75,1.0,1.5,2.0,3.0,4.0,8.0};
        double seconds;
        if(position<0.5f){ int i=std::min(9,static_cast<int>(std::floor(std::max(0.0f,position)*20.0f))); seconds=beats[i]*60.0/bpm; }
        else seconds=(1.0+(std::min(1.0f,position)-0.5f)*3998.0f)/1000.0;
        return sampleRate*std::min(2.0,std::max(0.001,seconds));
    }
    static float bounded(float x){ return std::isfinite(x)?x/(1.0f+0.12f*std::fabs(x)):0.0f; }
    uint32_t randomBits(){ rng_^=rng_<<13; rng_^=rng_>>17; rng_^=rng_<<5; return rng_; }
    float randomUnit(){return (randomBits()&0x00ffffffu)*(1.0f/16777215.0f);}
    float read(const std::vector<float>& b,double p)const{
        const double size=static_cast<double>(ringSize_); p=std::fmod(p,size); if(p<0)p+=size;
        const size_t i=static_cast<size_t>(p), j=(i+1)%ringSize_; const float f=static_cast<float>(p-i);
        return b[i]+(b[j]-b[i])*f;
    }
    void spawn(float len,float rate,float centerDelay,float spread,float texture){
        Grain* g=nullptr; for(auto&x:grains_)if(!x.active){g=&x;break;} if(!g)return;
        // Texture disperses individual grain read-heads around the smoothed center.
        // At full Texture the spread reaches +/- half a grain duration; Texture=0
        // keeps grains tightly centered. Clamp every start to the two-second ring.
        const double maxDelay=static_cast<double>(ringSize_-2);
        const double jitter=(static_cast<double>(randomUnit())*2.0-1.0)*
                            static_cast<double>(len)*0.5*static_cast<double>(texture);
        const double offset=std::min(maxDelay,std::max(1.0,
                            std::min(maxDelay,static_cast<double>(centerDelay))+jitter));
        const float sizeVariation=1.0f+(randomUnit()*2.0f-1.0f)*0.12f*texture;
        g->pos=static_cast<double>(write_)-offset;
        g->length=std::max(16.0f,len*sizeVariation); g->age=0; g->rate=rate;
        g->shape=std::min(0.95f,0.15f+texture*0.70f+randomUnit()*texture*0.15f);
        g->pan=(randomUnit()*2.0f-1.0f)*spread; g->active=true;
    }
    double sr_=44100.0; size_t ringSize_=0; std::vector<float> ringL_,ringR_;
    std::vector<float> rev_[4]; int revSize_[4]={0,0,0,0},revPos_[4]={0,0,0,0};
    Grain grains_[kMaxGrains]; uint64_t write_=0; float spawnCountdown_=0, smoothBlend_=0,smoothFb_=0,smoothPositionSamples_=0;
    float feedbackTapL_=0,feedbackTapR_=0; uint32_t rng_=0x13579bdu;
};
MPC_PLUGIN_ENTRY(NebulaGrains)
