# BODAQS

Shared language for the logger, sensor nodes and recorded sensor data.

## Language

**Logger web bundle**:
The versioned collection of presentation resources that provides the logger's
normal browser interface.

**Logger recovery interface**:
The logger's minimal browser interface for diagnosing unavailable web resources
and restoring a compatible logger web bundle.


**Desired configuration**:
The sensor settings saved by the user and owned by the logger.

**Effective configuration**:
The settings accepted and actually applied by a sensor's local driver or remote
node. Adjustments made when accepting a request are limited to explicitly
permitted alternatives.

**Configuration-effective state**:
The state in which an endpoint has a verified applied configuration, whether or
not acquisition is active.

**Configuration reconciliation**:
Establishing verified agreement between a participant's desired and effective
configuration under its current identity and authority. This agreement does not
by itself mean acquisition is active or that a recording is ready to start.

**Acquisition-active state**:
The state in which an endpoint is acquiring samples under its effective
configuration.

**Acquisition lease**:
A renewable, time-limited logger authorization for a node's participating
endpoints to acquire samples.

**Recording membership**:
A node's participation in a particular recording, which can remain in effect
after its acquisition stops and continues to prohibit configuration changes.

**Installation orientation**:
The rotation from an IMU's sensor-native frame to its body-local frame for a
particular physical installation.

**Sensor-native frame**:
The coordinate axes in which an IMU measures acceleration and angular velocity.

**Body-local frame**:
The forward, left and up coordinate axes of the bicycle assembly carrying an
IMU. For a frame-mounted IMU these coincide with the bicycle body frame;
steering and suspension motion can change that relationship for other mounts.
