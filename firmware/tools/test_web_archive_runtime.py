"""Feed the production archive installer parser fragmented real USTAR releases."""
import argparse
import io
from pathlib import Path
import subprocess
import tarfile
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default="g++")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory() as temporary:
        work = Path(temporary)
        archive = work / "valid.tar"
        with tarfile.open(archive, "w", format=tarfile.USTAR_FORMAT) as stream:
            for name, data in (("release/manifest.json", b"{}"), ("release/index.html", b"<h1>Logger</h1>")):
                info = tarfile.TarInfo(name)
                info.size = len(data)
                stream.addfile(info, io.BytesIO(data))
        fixture = work / "test.cpp"
        fixture.write_text(r'''
#include "WebArchive.h"
#include <cassert>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
struct Sink {
  std::vector<std::string> names, bodies;
  bool begin(const char* name, uint32_t) { names.emplace_back(name); bodies.emplace_back(); return true; }
  bool write(const uint8_t* bytes, size_t length) { bodies.back().append((const char*)bytes, length); return true; }
  bool end() { return true; }
};
int main(int argc, char** argv) {
  std::ifstream file(argv[1], std::ios::binary);
  std::string bytes((std::istreambuf_iterator<char>(file)), {});
  for (unsigned chunk : {1u, 7u, 511u, 2048u}) {
    Sink sink; WebArchive::Reader<Sink> reader(sink);
    for (size_t i=0; i<bytes.size(); i+=chunk)
      assert(reader.feed((const uint8_t*)bytes.data()+i, std::min<size_t>(chunk,bytes.size()-i)));
    assert(reader.finish()); assert(sink.names.size()==2);
    assert(sink.names[1]=="release/index.html"); assert(sink.bodies[1]=="<h1>Logger</h1>");
  }
  { Sink sink; WebArchive::Reader<Sink> reader(sink);
    assert(reader.feed((const uint8_t*)bytes.data(), 800)); assert(!reader.finish()); }
  { Sink sink; WebArchive::Reader<Sink> reader(sink);
    bytes[0]='?'; assert(!reader.feed((const uint8_t*)bytes.data(),512)); }
  assert(!WebArchive::safePath("../escape")); assert(!WebArchive::safePath("a/../escape"));
  assert(!WebArchive::safePath("/absolute")); assert(!WebArchive::safePath("a\\b"));
  assert(!WebArchive::safePath("a//b")); assert(WebArchive::safePath("release/index.html"));
}
''', encoding="utf-8")
        binary = work / "test.exe"
        subprocess.run([args.compiler, "-std=c++17", "-Wall", "-Wextra", "-I", str(root / "src"), str(fixture), "-o", str(binary)], check=True)
        subprocess.run([str(binary), str(archive)], check=True)
    print("Web archive runtime checks passed")


if __name__ == "__main__":
    main()
