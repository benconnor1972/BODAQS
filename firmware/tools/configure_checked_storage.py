"""Observe SD sector-write errors in every logger recipe, including idle saves."""
Import("env")

# Diagnostic recipes which exclude the logger sources explicitly clear the
# inherited extra_scripts list. Production/probe recipes supply their existing
# wrappers; other logger recipes use the small checked-storage wrapper.
env.AppendUnique(LINKFLAGS=["-Wl,--wrap=sdmmc_write_sectors"])
