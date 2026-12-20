Scriptname ShadowsInTheDarkness Hidden

; Native SKSE Papyrus API exposed by ShadowsInTheDarkness.dll (v0.1.0).
; Compatible with Skyrim SE 1.5.97 without requiring an ESP/ESL plugin.

; Starts Shroud of Shadow.
;   afDuration < 0.0  -> use INI [Timings] Duration (default)
;   afDuration == 0.0 -> unlimited until Stop / break / detection
;   afDuration > 0.0  -> explicit duration in seconds
Bool Function StartOpenStealth(Float afDuration = -1.0, Bool abIgnoreCooldown = false) global native

; Immediately stops Shroud of Shadow (ManualToggle).
Function StopOpenStealth() global native

; Toggles Shroud of Shadow (stops if active, otherwise starts using INI defaults).
Bool Function ToggleOpenStealth() global native

; Thread-safe state queries.
Bool Function IsOpenStealthActive() global native
Float Function GetRemainingDuration() global native
Float Function GetRemainingCooldown() global native
Float Function GetMaxThreatProgress() global native
Bool Function IsAmbushWindowOpen() global native
