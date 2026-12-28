#include "AudioDevice.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace
{
    void Check(bool ok, const char* reason) { if (!ok) throw std::runtime_error(reason); }
}

int main(int argc,char** argv) try
{
    using namespace Ant::Audio;
    using namespace std::chrono_literals;
    if(argc!=5) return 2;
    AudioDevice audio(true);
    // Keep the application mixer silent throughout the real device test.
    audio.Update({},0,false,0);
    Check(audio.GetStats().m_bDevice,"no XAudio2 mastering voice");
    audio.SetGains({.35,.5,.75});
    audio.RegisterEffect("dispatch",argv[1],argv[2]);
    audio.SetAmbient(argv[3],argv[4],.5f);
    for(int i=0;i<16;++i)
        audio.Play("dispatch",Ant::Math::Vector3(1,0,0),.5f,5.f,MixBus::Effects,40,"case");
    audio.Play("dispatch",{},.5f,5.f,MixBus::Interface,20);
    audio.Play("dispatch",{},.5f,5.f,MixBus::Interface,90);
    const auto saturated=audio.GetStats();
    Check(saturated.m_ActiveVoices==16 && saturated.m_Declined==1 && saturated.m_Stolen==1,
          "wrong priority or concurrency limit");
    audio.TrackEmitters([](std::string_view) -> std::optional<Ant::Math::Vector3> { return {}; });
    Check(audio.GetStats().m_StoppedEmitters==15,"retired emitter voices survived");
    std::this_thread::sleep_for(150ms);
    audio.Update({},0,true,0);
    const auto before=audio.GetStats();
    std::this_thread::sleep_for(90ms);
    const auto paused=audio.GetStats();
    Check(before.m_StreamSamples>0 && before.m_StreamSamples==paused.m_StreamSamples,"stream advanced while paused");
    audio.Reopen();
    audio.Update({},0,false,0);
    std::this_thread::sleep_for(180ms);
    audio.Update({},0,false,0);
    const auto now=audio.GetStats();
    Check(now.m_bDevice && now.m_Restarts==1 && now.m_StreamSamples>before.m_StreamSamples &&
          now.m_Gains==before.m_Gains && now.m_OneShots==before.m_OneShots,"device reinitialization lost mixer state");
    Check(now.m_bMetered && now.m_Rms[0]>0 && now.m_Rms[1]>0 &&
          now.m_Peak[0]>=now.m_Rms[0] && now.m_Peak[1]>=now.m_Rms[1],
          "stereo submix did not produce samples after reopening");
    const auto left=SpatialStereoMix({},0,{0,-1,0},2);
    const auto right=SpatialStereoMix({},0,{0,1,0},2);
    Check(std::abs(left[0]-.25)<1e-6 && std::abs(right[1]-.25)<1e-6 && left[1]==0 && right[0]==0,
          "unexpected stereo matrix");
    std::cout<<"BusProof {\"streamSamples\":"<<now.m_StreamSamples<<",\"stolen\":"<<now.m_Stolen
             <<",\"declined\":"<<now.m_Declined<<",\"ownerRetired\":"<<now.m_StoppedEmitters
             <<",\"deviceReopens\":"<<now.m_Restarts<<",\"oneShots\":"<<now.m_OneShots
             <<",\"underrunPasses\":"<<now.m_Starved<<",\"glitches\":"<<now.m_Glitches
             <<",\"peak\":["<<now.m_Peak[0]<<","<<now.m_Peak[1]<<"],\"rms\":["<<now.m_Rms[0]<<","<<now.m_Rms[1]<<"]}\n";
    return 0;
}
catch(const std::exception& e)
{
    std::cerr<<e.what()<<'\n';
    return 1;
}
