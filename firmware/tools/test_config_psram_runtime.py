"""Actual configuration persistence/edit logic with unavailable and recovered PSRAM."""
import argparse
from pathlib import Path
import subprocess
import tempfile

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',default='g++');args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    json_include=root/'.pio/libdeps/bodaqs_a8v1_0_7_0_alpha/ArduinoJson/src'
    fixture='#include "CalibrationActivity.h"\n#include "RecordingProfileLegacyRead.h"\n'+(root/'test/sensor_config_runtime_fixture.cpp').read_text(encoding='utf-8')
    fixture=fixture[:fixture.index('// PRODUCTION_API')]
    allocator=r'''
bool psramAvailable=false;unsigned allocationCalls=0;
constexpr unsigned MALLOC_CAP_SPIRAM=1,MALLOC_CAP_8BIT=2;
void* heap_caps_malloc(size_t bytes,unsigned caps){
 ++allocationCalls;assert(caps==3 && bytes==sizeof(ParamStore)*MAX_SENSORS);
 return psramAvailable?std::malloc(bytes):nullptr;
}
'''
    source='\n'.join(l for l in (root/'src/ConfigManager.cpp').read_text(encoding='utf-8').splitlines() if not l.startswith('#include'))
    edit='\n'.join(l for l in (root/'src/SensorConfigEdit.cpp').read_text(encoding='utf-8').splitlines() if not l.startswith('#include'))
    fixture=fixture.replace('// PRODUCTION_CONFIG',allocator+source).replace('// PRODUCTION_EDIT',edit)
    fixture+=r'''
int main(){
 disk="# preserve-original-file";
 ConfigManager::begin("loggercfg");
#if defined(BODAQS_ESP32S3_MINI_N4R2)
 assert(allocationCalls==1 && g_stores==nullptr);
 assert(ConfigManager::configurationBlocker().indexOf("memory unavailable")>=0);
 assert(!ConfigManager::configurationMutable());
 LoggerConfig candidate;candidate.sensorN=1;SensorSpec out;
 // A standalone value has independent, empty parameters; live backing still fails closed.
 assert(candidate.getSensorSpec(0,out) && out.params.size()==0);
 assert(!ConfigManager::getSensorSpec(0,out));
 assert(!ConfigManager::load(candidate));
 assert(!ConfigManager::save(candidate));
 assert(!ConfigManager::appendSensor(SensorType::AnalogPot,"bad"));
 char line[]="sensor0.type=analog_pot";
 assert(!ConfigManager::parseLine(line,candidate));
 {SensorConfigEdit edit;assert(!edit.ready());}
 assert(disk=="# preserve-original-file");
 psramAvailable=true;ConfigManager::begin("loggercfg");
#endif
 assert(ConfigManager::configurationMutable() && ConfigManager::configurationBlocker().length()==0);
 assert(ConfigManager::appendSensor(SensorType::AnalogPot,"front"));
 assert(ConfigManager::saveSensorParamByIndex(0,"pin","36"));
 SensorSpec bound;assert(ConfigManager::getSensorSpec(0,bound));
 ParamStore* stable=&g_stores[0];String value;
 assert(bound.params.get("pin",value) && value=="36");
 const unsigned allocated=allocationCalls;
 psramAvailable=false;assert(ConfigManager::reload());
 assert(&g_stores[0]==stable && allocationCalls==allocated);
 assert(bound.params.get("pin",value) && value=="36");
 {
  SensorConfigEdit edit;assert(edit.ready());
  assert(ConfigManager::saveSensorParamByIndex(0,"pin","37"));
  assert(ConfigManager::appendSensor(SensorType::AnalogPot,"scratch"));
 } // Unsaved editor restores the in-memory snapshot without reallocating backing.
 assert(ConfigManager::sensorCount()==1 && &g_stores[0]==stable);
 assert(bound.params.get("pin",value) && value=="36");
 assert(ConfigManager::save(ConfigManager::get()));
 const String saved=disk;
 {
  SensorConfigEdit edit;assert(edit.ready());
  assert(g_stores[0].set("pin","38"));
  saveOk=false;char error[120];
  assert(edit.commit(ConfigManager::get(),error,sizeof(error))==SensorConfigEdit::Result::SaveFailed);
  saveOk=true;
 }
 assert(disk==saved && bound.params.get("pin",value) && value=="36");
 ConfigManager::begin("loggercfg");assert(&g_stores[0]==stable);
 assert(ConfigManager::reload());assert(bound.params.get("pin",value) && value=="36");
 assert(allocationCalls==allocated);
 puts("config storage: PSRAM failure blocks START/mutations, preserves disk, retries, stable ParamPacks, reload and edit rollback passed");
}
'''
    with tempfile.TemporaryDirectory(prefix='bodaqs-config-psram-') as temp:
        cpp=Path(temp)/'runtime.cpp';cpp.write_text(fixture,encoding='utf-8')
        for a8 in (False,True):
            exe=Path(temp)/f'run{a8}.exe'
            flags=['-DBODAQS_ESP32S3_MINI_N4R2=1'] if a8 else []
            subprocess.run([args.compiler,'-std=gnu++2a','-Wall','-Wno-unused',*flags,
              '-I',str(json_include),'-I',str(root/'test/stubs'),'-I',str(root/'src'),str(cpp),
              str(root/'src/ImuAdmission.cpp'),str(root/'src/SensorParams.cpp'),str(root/'src/SensorAssignment.cpp'),
              str(root/'can-fd/common/protocol/bodaqs_control.c'),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)
if __name__=='__main__':main()
