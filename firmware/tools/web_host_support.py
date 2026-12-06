"""Small Arduino SDK adapters shared by public web-route host fixtures."""
from runtime_test_helpers import definition


def write_arduino(folder,root):
    source=(root/'test/stubs/Arduino.h').read_text(encoding='utf-8')
    source=source.replace('class String {\npublic:', '''class String {
public:
 bool concat(const char* text) {*this += text;return true;}
 bool concat(const char* text,size_t length) {for(size_t i=0;i<length;++i)*this+=text[i];return true;}
''')
    reserve=definition(source,'    void reserve(')
    updated=reserve.replace('void reserve','bool reserve')
    updated=updated[:-1]+'return buf_ != nullptr;\n    }'
    source=source.replace(reserve,updated)
    source=source.replace('    String(unsigned int value)', '    String(unsigned long value) : String(static_cast<unsigned long long>(value)) {}\n    String(unsigned int value)')
    source += '\n#include <time.h>\n#ifdef _WIN32\ninline tm* localtime_r(const time_t* value,tm* result) {return localtime_s(result,value)==0?result:nullptr;}\n#endif\n'
    (folder/'Arduino.h').write_text(source,encoding='utf-8')


def json_include(root):
    return root/'.pio/libdeps/bodaqs_a8v1_0_7_0_alpha/ArduinoJson/src'
