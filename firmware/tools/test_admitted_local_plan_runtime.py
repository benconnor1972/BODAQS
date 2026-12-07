"""Exercise the actual local plan at its admitted membership boundary."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from runtime_test_helpers import definition


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',default='g++')
    args=parser.parse_args();root=Path(__file__).resolve().parents[1]
    source=(root/'src/SensorManager.cpp').read_text(encoding='utf-8')
    actual='\n'.join(definition(source,signature) for signature in (
        '  bool participates_(', '  void addSessionIssue_(',
        'bool validateLoggingStart(', 'uint32_t sessionParticipantMask('))
    config_source=(root/"src/ConfigManager.cpp").read_text(encoding="utf-8")
    config_access="\n".join(definition(config_source,sig) for sig in ("uint8_t LoggerConfig::sensorCount(", "bool LoggerConfig::getSensorSpec("))
    fixture=(root/'test/admitted_local_plan_runtime_fixture.cpp').read_text(encoding='utf-8').replace('// ACTUAL_PLAN',actual).replace('// ACTUAL_CONFIG_ACCESS',config_access)
    with tempfile.TemporaryDirectory(prefix='bodaqs-admitted-plan-') as temp:
        cpp,exe=Path(temp)/'test.cpp',Path(temp)/'test.exe';cpp.write_text(fixture,encoding='utf-8')
        subprocess.run([args.compiler,'-std=c++17','-Wall','-Wextra','-Werror','-DBODAQS_PRODUCTION_RECORDING=1',
                        '-I',str(root/'test/stubs'),'-I',str(root/'src'),str(cpp),str(root/'src/SensorCaptureChoice.cpp'),str(root/'src/SensorParams.cpp'),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
    print('Actual local plan preserves admitted masks and strict/best-effort failures')


if __name__=='__main__':
    main()
