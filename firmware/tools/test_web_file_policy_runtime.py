"""Exercise the file API's public admission policy, including FAT aliases."""
import argparse
from pathlib import Path
import subprocess
import tempfile

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',default='g++'); args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory() as temporary:
        source=Path(temporary)/'test.cpp'; binary=Path(temporary)/'test.exe'
        source.write_text(r'''
#include "WebFilePolicy.h"
#include <cassert>
int main() {
  assert(WebFilePolicy::validPath("/"));
  assert(WebFilePolicy::validPath("/ride 1/a.bdq"));
  for (const char* path : {"/../www", "/x/./file", "/x//file", "/www./app.js", "/www /app.js", "/x\\file", "relative", "/x:a"})
    assert(!WebFilePolicy::validPath(path));
  assert(WebFilePolicy::protectedPath("/www"));
  assert(WebFilePolicy::protectedPath("/WWW/bundles/release"));
  assert(!WebFilePolicy::protectedPath("/www-backup/file"));
  for (const char* path : {"/config", "/CONFIG/loggercfg.json", "/config/loggercfg.commit.0.json", "/config/loggercfg.edit.json", "/loggercfg.txt.original-backup"})
    assert(WebFilePolicy::configurationPath(path));
  assert(!WebFilePolicy::configurationPath("/configuration/ride.bdq"));
  assert(WebFilePolicy::configurationPath("/loggercfg-ride.bdq"));
  assert(!WebFilePolicy::configurationPath("/rides/config.json"));
}
''',encoding='utf-8')
        subprocess.run([args.compiler,'-std=c++17','-include','initializer_list','-I',str(root/'src'),str(source),'-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True)
    print('Web file policy checks passed')

if __name__=='__main__': main()
