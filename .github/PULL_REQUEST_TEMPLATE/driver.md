Summary


Driver & Hardware Info

- Driver Name / Directory: (e.g., driver/...)
- Target Architecture: (e.g., amd64)
- Target Hardware / Device:
- JII Filter Condition:

Interface & Bundle Contract (RX / R)

- RX (Pure Functions):
- R (Read-Only Data / Constants):

Architecture Compliance Checklist

- [ ] Stateless (No W): Contains no mutable global/static state (W); strictly uses local variables (RX) and read-only constants (R)
- [ ] No Interrupt Handling: Does not manage or register interrupts internally (delegated to payload)
- [ ] No Hotplug Logic: Assumes static hardware configuration resolved at JII
- [ ] Registration: Added to drvlist and exposed via pointer table
- [ ] Build & CI: ./build.sh succeeds and Run.yml test workflow passes

Verification / Notes
