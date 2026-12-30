# Changelog

## v1.0.1

- Keep the Mute light off while an active SAD Edge assignment replaces the default Mute shortcut, including during Bullet Time.
- Restore the normal Bullet Time light when the Edge assignment is removed. Preserve platform control when the indicator is disabled or another INI shortcut is configured.

## v1.0.0

First public release of Spacetime – Native DualSense Compatibility for Spacetime 1.3.0 and Starfield 1.16.244.0.

- Added a configurable DualSense and DualSense Edge shortcut for Bullet Time, with Mute as the default.
- Added single-button shortcuts, combinations of up to three buttons and an optional hold duration.
- Added a Mute indicator that follows Bullet Time when activated from the controller or the original hotkey.
- Added optional integration with SAD's Companion API for Edge assignments and Bluetooth indicator support.
- Prevented duplicate Edge assignments and restored the configured shortcut when the Edge assignment is removed.
- Added safeguards for blocked menus, focus changes, held buttons and controller reconnections.
- Kept Spacetime's original files and hotkey intact. USB operation works independently of SAD.
