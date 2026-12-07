# BODAQS

Shared language for bicycle data acquisition, session processing, libraries and analysis.

## Language

**Upload mode**:
The logger mode in which recordings can be transferred and starting a recording
is prohibited.

**USB drive access**:
Access to the A8 logger's SD card as a writable drive on a connected computer,
available only while the logger is in upload mode.

**Best-effort recording**:
A recording policy that allows available, usable requested sensors to participate
when other requested sensors are unavailable, while making omissions explicit.

**Strict recording**:
A recording policy that requires at least one requested sensor and all requested
sensors to be available and usable before recording begins, and ends the
recording if a participating sensor is lost or suffers terminal acquisition failure.

**Recording profile**:
A named recording recipe selecting participation, capture settings and recording
policy for sensors in a shared installation.

**Capture mode**:
A sensor-specific acquisition and retained-sample choice that determines the
temporal detail and interpretation of its recorded measurements.

**Sensor installation**:
The shared description of a sensor's identity, physical connection, measurement
role, calibration and mounting context.

**Diagnostic-only session**:
A recording containing session, configuration and health evidence without any
participating measurement sensors.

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

**Export settings**:
A library's choices about which exports to generate and how those exports are
configured.

**Automated export**:
An export generated as part of processing a session for use outside BODAQS.

**CSV export**:
A flat-file representation of a BDQ recording, with a CSV file for each exported
recorded stream and accompanying JSON metadata.

**Compatibility export**:
An export of session data in a form accepted by another suspension-analysis
application.

**Export result**:
The recorded outcome of an export attempt for one recording, processing run
and export type.
