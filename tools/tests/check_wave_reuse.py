"""Exercise production one-shot playback against an offline miniaudio engine."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--compiler", default="g++")
args = parser.parse_args()
audio = Path(__file__).resolve().parents[2] / "src/audio"
source = (audio / "MiniaudioBackend.cpp").read_text(encoding="utf-8")
source = source.replace('#include "Audio.h"', '').replace('#include "core/File.h"', '')
source = source.replace('#include "DebugLog.h"', r'''
#include <cassert>
#include <cstdio>
#define DebugLogEnabled(...) false
#define DbgAlways(...) ((void)0)
class CWave {
public:
    std::shared_ptr<unsigned char[]> storage;
    unsigned char* m_fileImage;
    int m_fileSize;
};
struct { template<class T> T* GetAs(const char*) { return nullptr; } } g_resMgr;
struct { unsigned char* GetData(const char*, int*) { return nullptr; } } g_fileMgr;
''')
source = source.replace("private:", "public:").replace(
    "ma_engine_config engineConfig = ma_engine_config_init();",
    """ma_engine_config engineConfig = ma_engine_config_init();
        engineConfig.noDevice = MA_TRUE;
        engineConfig.channels = 2;
        engineConfig.sampleRate = 48000;""")
source += r'''
int main() {
    for (unsigned rate : {22050u, 48000u}) {
        MiniaudioAudioBackend backend;
        assert(backend.Init());
        constexpr int size = 44 + 1024;
        CWave wave{std::shared_ptr<unsigned char[]>(new unsigned char[size]{}), nullptr, size};
        auto* p = wave.m_fileImage = wave.storage.get();
        auto put = [&](int pos, unsigned n, int len=4) {
            for (int i=0; i<len; ++i) p[pos+i] = (n >> (8*i)) & 255;
        };
        std::memcpy(p, "RIFF",4); put(4,size-8);
        std::memcpy(p+8, "WAVEfmt ",8); put(16,16);
        put(20,1,2); put(22,1,2); put(24,rate); put(28,rate*2);
        put(32,2,2); put(34,16,2); std::memcpy(p+36,"data",4); put(40,size-44);
        for (int i=0; i<512; ++i) put(44+i*2,(i*431)%12000,2);
        auto play = [&] { assert(backend.PlayLoadedWave("test.wav", 0.25f, &wave)); };
        auto mix = [&] {
            std::vector<float> output(4096*2);
            assert(ma_engine_read_pcm_frames(&backend.m_engine, output.data(), 4096, nullptr) == MA_SUCCESS);
            assert(*std::max_element(output.begin(),output.end()) > 0.01f);
            return output;
        };
        play();
        auto* initial = backend.m_activeSounds.front().get();
        auto reference = mix();
        backend.TrimFinishedSounds();
        assert(backend.m_idle.size()==1);
        play();
        assert(backend.m_activeSounds.front().get()==initial);
        assert(reference == mix());
        play(); play();
        assert(backend.m_activeSounds.size()==2);
        wave.storage.reset();
        auto both = mix();
        for (size_t i=0; i<both.size(); ++i) assert(both[i] == 2*reference[i]);
        backend.StopAllSounds();
        assert(backend.m_activeSounds.empty() && backend.m_idle.empty());
    }
    puts("PASS: identical fresh and reused PCM, independent voices, resource eviction and stop");
}
'''
with tempfile.TemporaryDirectory() as temp:
    cpp = Path(temp) / "offline.cpp"
    cpp.write_text(source, encoding="utf-8")
    exe = Path(temp) / "offline.exe"
    subprocess.run([args.compiler, "-std=c++17", "-O1", "-I", str(audio),
                    str(cpp), "-o", str(exe)], check=True)
    env = os.environ.copy()
    env["PATH"] = str(Path(args.compiler).resolve().parent) + os.pathsep + env["PATH"]
    subprocess.run([str(exe)], env=env, check=True)
