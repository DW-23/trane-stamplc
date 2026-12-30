"""trane_zone: passive climate entity for one Trane UX360/SC360 zone.

The component never talks to the CAN bus itself.  YAML lambdas feed it the
state decoded from the bus (update_* methods) and its set_*_action automations
build/transmit the actual CAN JSON.  It adds: native Fahrenheit, deadband and
range clamping, no optimistic state, and write verification with retry.
"""

CODEOWNERS = []
