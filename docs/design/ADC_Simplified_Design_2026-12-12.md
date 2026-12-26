# Simplified ADC candidates: present ADS1220 accuracy as the design aim

2026-12-12. This is the current revision, replacing the more elaborate [r2 sensor-case proposals](ADC_Sensor_Case_Design_2026-12-12.md). No improvement in practical sensor accuracy is required. The cases remain 5 kΩ/10 kΩ pots and AS5600 analog outputs with cables below 20 cm.

| Candidate | Earlier parts → simplified parts | Simplified schematic | KiCad project |
| --- | ---: | --- | --- |
| ADS8588S | **98 → 58** (41% fewer) | [PDF](../../hardware/local-acquisition-candidates-r3/ads8588s_sensor_cases/Candidate.pdf) | [Project](../../hardware/local-acquisition-candidates-r3/ads8588s_sensor_cases/Candidate.kicad_pro) |
| ADS131M08 | **103 → 71** (31% fewer) | [PDF](../../hardware/local-acquisition-candidates-r3/ads131m08_sensor_cases/Candidate.pdf) | [Project](../../hardware/local-acquisition-candidates-r3/ads131m08_sensor_cases/Candidate.kicad_pro) |

Counts include the ADC, analog power/support components and nine connectors, but not the separate acquisition MCU. Original logger hardware is unchanged.

**ADS8588S loses all external input buffers and their power circuitry.** Its inputs use simple 100 Ω / 220 pF networks. Calculated additional pot loading is about 0.044% of sensor span for 5 kΩ and 0.083% for 10 kΩ in the stated 25°C model. These are small practical trade-offs, not proof of identical ADS1220 accuracy; ordinary endpoint calibration does not remove all of this loading error.

With an assumed +20% corner in pot resistance, allow about **0.1% of sensor span** for this loading term on a nominal 10 kΩ pot. This is additional error, not an achieved whole-system accuracy specification.

**ADS131M08 keeps one buffer per channel instead of two.** A lower-resistance divider feeds the ADC directly. Its roughly 0.101% typical ADC-loading term is largely a static scale factor, which per-channel calibration can remove; temperature/impedance variation remains. Keeping the first buffer avoids appreciable position-dependent pot loading. The divider bank adds approximately 17.7 mA at all-channel full scale, so fewer parts do not imply less power in every case.

Both retain sensor/reference tracking. The original ADS1220 design shares its sensor supply and ADC reference; replacing this with unrelated rails would discard a useful accuracy property. Both omit the optional rail-monitor network. The full AS5600 supply/load assumptions and the 100 mA sensor-bank budget remain.

The ADS8588S is now clearly the simpler circuit. M08 still has a lower priced IC subtotal, but its remaining analog support matters to complete cost. The r2 assertion that cost strongly favours M08 should therefore be read alongside this revised assessment, rather than taken as a final BOM verdict.

See the [full design notes, calibration requirements and remaining limits](../../hardware/local-acquisition-candidates-r3/DESIGN_NOTES.md), [component-count comparison](../../hardware/local-acquisition-candidates-r3/component_comparison.json) and [validation report](../../hardware/local-acquisition-candidates-r3/validation/validation_report.json). These are engineering proposals; they have not been bench-qualified against the original subsystem, and no numerical equality in whole-system accuracy is claimed.
