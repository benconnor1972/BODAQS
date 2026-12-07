// Static assets now use the SD bundle lifecycle, exercised by web runtime tests.
// Keep portable admission checks in the regular host runner as well.
#include "WebArchive.h"
#include "WebFilePolicy.h"
#include <cstdio>
int runRoutesStaticTests() {
  int failed=0;
  auto check=[&](bool condition){if(!condition)++failed;};
  check(WebArchive::safePath("release/index.html"));
  check(!WebArchive::safePath("../escape"));
  check(WebFilePolicy::validPath("/ride/file.bdq"));
  check(!WebFilePolicy::validPath("/www./index.html"));
  check(WebFilePolicy::protectedPath("/WWW/bundles/current"));
  check(!WebFilePolicy::protectedPath("/www-copy/file"));
  printf("Web asset admission: %d failures\n",failed);
  return failed;
}
