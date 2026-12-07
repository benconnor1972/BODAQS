#include "CanImuCaptureWindow.h"
#include <cassert>
#include <cmath>
#include <initializer_list>
int main() {
  CanImuCaptureWindow window;
  window.begin(833,ImuInstallationPlane::YZ,1);
  for(unsigned i=0;i<3415;++i)window.add(0,0,1,0,0,0);
  auto result=window.finish();
  assert(result.accepted && result.sampleCount==3332);
  // +sensor X is left, sensor Z is up => bicycle forward is -sensor Y.
  assert(std::fabs(result.matrix[0][1]+1)<1e-5);
  assert(std::fabs(result.matrix[1][0]-1)<1e-5);
  assert(std::fabs(result.matrix[2][2]-1)<1e-5);
  window.incident();assert(!window.finish().accepted);
  const float expected[3][2][3][3]={
    {{{-1,0,0},{0,0,1},{0,1,0}},{{1,0,0},{0,0,-1},{0,1,0}}},
    {{{0,-1,0},{1,0,0},{0,0,1}},{{0,1,0},{-1,0,0},{0,0,1}}},
    {{{1,0,0},{0,1,0},{0,0,1}},{{-1,0,0},{0,-1,0},{0,0,1}}}
  };
  for(unsigned plane=0;plane<3;++plane)for(unsigned sign=0;sign<2;++sign)for(unsigned rate:{833u,1667u,3333u}) {
    window.begin(rate,ImuInstallationPlane(plane),sign?-1:1);
    for(unsigned n=0;n<rate*4+rate/10;++n)window.add(0,plane==0?1:0,plane==0?0:1,0,0,0);
    const auto capture=window.finish();assert(capture.accepted && capture.sampleCount==4*rate);
    for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)assert(std::fabs(capture.matrix[i][j]-expected[plane][sign][i][j])<1e-5);
  }
  window.begin(833,ImuInstallationPlane::XZ,1);
  for(unsigned n=0;n<3415;++n)window.add(0,0,1,0,0,6);
  assert(window.finish().rejectionMask & ImuOrientationRejection::kGyroMotionDetected);
  window.begin(833,ImuInstallationPlane::XZ,1);
  for(unsigned n=0;n<3415;++n)window.add(0,.1,.995,0,0,0);
  assert(window.finish().rejectionMask & ImuOrientationRejection::kRollOutsideLimit);
}
