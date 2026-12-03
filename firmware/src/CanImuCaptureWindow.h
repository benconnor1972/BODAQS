#pragma once
#include "ImuOrientation.h"
#include <algorithm>
#include <cmath>

// Streaming physical-unit statistics: constant space at every supported ODR.
class CanImuCaptureWindow {
  struct Stats {
    unsigned n=0;double mean=0,m2=0;
    void add(double x){++n;const double delta=x-mean;mean+=delta/n;m2+=delta*(x-mean);}
    double deviation()const{return n>1?std::sqrt(m2/(n-1)):0;}
  };
  Stats accel_[3],gyro_[3],magnitude_;
  unsigned target_=0,settle_=0,seen_=0;
  float maximumGyro_=0;
  bool incident_=false;
  ImuInstallationPlane plane_=ImuInstallationPlane::XZ;
  int8_t sign_=1;
public:
  void begin(unsigned rate,ImuInstallationPlane plane,int8_t sign){
    *this=CanImuCaptureWindow{};target_=rate*4;settle_=rate/10;plane_=plane;sign_=sign;
  }
  unsigned count()const{return magnitude_.n;}
  bool complete()const{return target_ && count()>=target_;}
  void incident(){incident_=true;}
  void add(double ax,double ay,double az,double gx,double gy,double gz){
    if(!std::isfinite(ax+ay+az+gx+gy+gz)){incident();return;}
    if(seen_++<settle_ || complete())return;
    const double a[]={ax,ay,az},g[]={gx,gy,gz};
    for(unsigned i=0;i<3;++i){accel_[i].add(a[i]);gyro_[i].add(g[i]);}
    magnitude_.add(std::sqrt(ax*ax+ay*ay+az*az));
    maximumGyro_=std::max(maximumGyro_,float(std::sqrt(gx*gx+gy*gy+gz*gz)));
  }
  ImuOrientationCalibration finish()const{
    ImuOrientationCalibration out;out.plane=plane_;out.normalSign=sign_;out.sampleCount=count();
    out.settlingSampleCount=std::min(seen_,settle_);
    out.accelMagnitudeMeanG=magnitude_.mean;out.accelMagnitudeStdG=magnitude_.deviation();
    out.maximumGyroMagnitudeDps=maximumGyro_;
    for(unsigned i=0;i<3;++i){out.meanAccelRaw[i]=accel_[i].mean;out.gyroStdMaximumDps=std::max(out.gyroStdMaximumDps,float(gyro_[i].deviation()));}
    using namespace ImuOrientationRejection;
    if(!complete() || count()<800)out.rejectionMask|=kInsufficientSamples;
    if(incident_)out.rejectionMask|=kQualityIncident;
    // Match the established BMI270 physical stationary checks, independent of raw ranges.
    if(std::fabs(out.accelMagnitudeMeanG-1)>0.15)out.rejectionMask|=kAccelMeanOutsideGravityBand;
    if(out.accelMagnitudeStdG>0.03)out.rejectionMask|=kAccelMagnitudeUnstable;
    if(out.gyroStdMaximumDps>0.5)out.rejectionMask|=kGyroUnstable;
    if(out.maximumGyroMagnitudeDps>5)out.rejectionMask|=kGyroMotionDetected;
    if(!ImuOrientation::solve(plane_,sign_,out.meanAccelRaw,out.matrix,out.rollDeviationDeg))out.rejectionMask|=kInvalidGeometry;
    if(out.rollDeviationDeg>ImuOrientation::kMaximumRollDeviationDeg)out.rejectionMask|=kRollOutsideLimit;
    out.accepted=!out.rejectionMask;
    if(out.accepted)ImuOrientation::matrixToQuaternion(out.matrix,out.quaternionWxyz);
    return out;
  }
};
