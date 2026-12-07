"""Average actual calibration reads, retaining valid zero and rejecting missing data."""
from pathlib import Path
import subprocess
import tempfile
from runtime_test_helpers import definition


def main():
    root = Path(__file__).resolve().parents[1]
    source = (root / "src/CalCapture.cpp").read_text(encoding="utf-8")
    source = "\n".join(line for line in source.splitlines() if not line.startswith("#include"))
    fixture = r'''#include <cassert>
#include <cstdint>
#include <vector>
static unsigned long now=0;
unsigned long millis(){return now;}
void delay(unsigned long ms){now+=ms;}
#include "CalCapture.h"
struct Sensor {
 std::vector<int32_t> values;size_t index=0;
 bool hasRawCounts() const{return !values.empty();}
 int32_t currentRawCounts(){const auto value=values[index%values.size()];++index;return value;}
};
// ACTUAL
int main(){
 Sensor zero{{0}};assert(sampleAverageCounts(&zero,10,5)==0);
 Sensor valid{{INT32_MIN,10,20}};assert(sampleAverageCounts(&valid,9,5)==15);
 Sensor absent{{INT32_MIN}};const auto before=now;
 assert(sampleAverageCounts(&absent,10,5)==INT32_MIN && now-before<=15);
 RangeCapture range;assert(!range.captureStart(&absent));assert(!range.haveStart);
 assert(range.captureStart(&zero));assert(!range.valid());
 Sensor moved{{100}};assert(range.captureFinish(&moved) && range.valid());
 assert(sampleAverageCounts(nullptr)==INT32_MIN);
}
'''.replace("// ACTUAL", source)
    with tempfile.TemporaryDirectory(prefix="bodaqs-calibration-capture-") as folder:
        cpp, exe = Path(folder) / "calibration.cpp", Path(folder) / "calibration.exe"
        (Path(folder)/"Arduino.h").write_text("#pragma once\n#include <cstddef>\n#include <cstdint>\n",encoding="utf-8")
        cpp.write_text(fixture, encoding="utf-8")
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", folder, "-I", str(root / "test/stubs"), "-I", str(root / "src"), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    manager=(root/"src/SensorManager.cpp").read_text(encoding="utf-8")
    menu=(root/"src/MenuSystem.cpp").read_text(encoding="utf-8")
    fixture=r'''#include <cassert>
#include <cstdint>
#include <cstddef>
constexpr uint8_t MAX_SENSORS=32;
struct Sensor {unsigned reads=0;bool hasRawCounts()const{return true;}int32_t currentRawCounts(){++reads;return 7;}};
namespace SensorManager {
Sensor* s_list[MAX_SENSORS]={};
// LOOKUP
Sensor* at(uint8_t index){return get(index);}
}
enum class State {CalibDetail};enum class CalUiPhase {RangeActive};
State s_state=State::CalibDetail;CalUiPhase s_calUiPhase=CalUiPhase::RangeActive;
uint8_t s_calSel=1;unsigned long s_lastRangeTrackMs=0,now=10;
unsigned long millis(){return now;}
// MENU
int main(){
 Sensor first,second;SensorManager::s_list[1]=&first;SensorManager::s_list[2]=&second;
 tickActiveRangeCalibration_();assert(first.reads==1 && second.reads==0);
 now+=3;s_calSel=2;tickActiveRangeCalibration_();assert(first.reads==1 && second.reads==1);
}
'''.replace("// LOOKUP", "\n".join(definition(manager,sig) for sig in ("Sensor* getConfiguredSensor(","Sensor* get("))).replace("// MENU",definition(menu,"  static void tickActiveRangeCalibration_() {"))
    with tempfile.TemporaryDirectory(prefix="bodaqs-calibration-slot-") as folder:
        cpp,exe=Path(folder)/"slots.cpp",Path(folder)/"slots.exe"
        cpp.write_text(fixture,encoding="utf-8")
        subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror",str(cpp),"-o",str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
    print("Calibration: valid zero, averaging, absent reads, bounded retry, range validity and catalogue holes passed")


if __name__ == "__main__":
    main()
