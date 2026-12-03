# Bind CAN installation orientation to the physical installation

On 3 December 2026, the installation-alignment design selected logger-owned
capture evidence bound to the node assembly UID, endpoint and installation
declaration, rather than treating a normalized saved quaternion or CAN address
as sufficient acceptance. Existing quaternion-only CAN settings are preserved
but require recapture for acceptance in new recordings: replacement at the same
address can otherwise silently apply an unrelated installation transform.
Node reboot preserves orientation; remounting or repair of the same assembly
requires operator clear/recapture because the node UID cannot detect it.

Raw sensor-native recording remains available with orientation unset, while
accepted transforms are applied by host analysis. See the
[design record](../firmware/CAN_IMU_Installation_Alignment_Design.md) for scope,
agreed behavior and acceptance criteria.
