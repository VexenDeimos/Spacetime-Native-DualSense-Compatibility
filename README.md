# Spacetime – Native DualSense Compatibility

**v1.0.1** · Windows x64 · Starfield 1.16.244.0 · Spacetime 1.3.0

Press the Mute button below the PS button to start Bullet Time. Press it again to stop. With the default Mute shortcut, the light follows Bullet Time even when you use Spacetime's original hotkey. Holding the button triggers the action once.

This independent SFSE plugin supports DualSense and DualSense Edge. It leaves the original Spacetime files, keyboard and mouse bindings, and gameplay settings intact.

## Requirements

- Starfield 1.16.244.0, a matching SFSE installation and Address Library for SFSE Plugins.
- [Spacetime 1.3.0](https://www.nexusmods.com/starfield/mods/19145) with its original `BulletTimeNative.dll`. The patch checks the supported build at startup.
- A physical DualSense or DualSense Edge. Disable Steam Input and controller emulation for Starfield.

| Feature | Requirement |
|---|---|
| USB shortcut and Mute light | Works independently of SAD |
| Bluetooth shortcut | [Starfield Advanced DualSense (SAD)](https://github.com/VexenDeimos/Starfield-Advanced-DualSense) for full controller reports |
| Bluetooth Mute light | SAD with Companion API v1 indicator support |
| In-game Edge assignments | DualSense Edge, SAD with Companion API v1 and SFSE Menu Framework |

SAD v1.0.0 predates the Companion API. The patch and SAD have independent version numbers. Install SAD separately if you use its features.

## Installation

1. Install and enable the original Spacetime mod.
2. Install the compatibility patch as a separate mod in MO2. Its root should contain the `SFSE` folder. For manual installation, put that folder under Starfield's `Data` directory.
3. Keep only one copy of the compatibility plugin enabled. Disable earlier test versions before starting Starfield.

The patch installs two files under `SFSE\Plugins`.

- `Spacetime_DualSenseCompatibility.dll`
- `Spacetime_DualSenseCompatibility.ini`

To uninstall, disable the compatibility patch in MO2 or remove those two files. The original mod remains installed.

## Configuration

Close Starfield before editing `Spacetime_DualSenseCompatibility.ini`. Changes apply on the next launch. The original mod manages its own `BulletTime.ini`.

| Setting | Default | Purpose |
|---|---|---|
| `Shortcut` | `Mute` | One button or a combination of up to three, such as `L2+R3`. Hold the modifiers and press the last button. |
| `HoldMilliseconds` | `0` | Set a hold duration from 0 to 3000 milliseconds. |
| `MuteIndicator` | `1` | Follow Bullet Time with the Mute shortcut. Keep the lamp off while SAD replaces Mute with an Edge assignment. Set to 0 for normal device control. |
| `OfferEdgeAction` | `1` | Offer the action to SAD's Edge menu when the API is available. |
| `Diagnostics` | `0` | Set to 1 to log shortcut decisions and light changes. |

The INI lists the accepted button names. Buttons retain their existing game and hardware functions. The patch only controls the indicator. A physical Mute press may also affect the microphone through the platform.

## DualSense Edge assignments

In SAD's **Edge** tab, choose an Edge button, select **Spacetime → Toggle Bullet Time**, then choose **Apply and Save All**. Remove any unwanted additional targets on that button. Only one Edge button can own the Spacetime action at a time.

An active Edge assignment takes priority over the INI shortcut. With `Shortcut=Mute` and `MuteIndicator=1`, the light stays off while the assignment is active. The platform can still mute the microphone when you press Mute, even with the lamp dark. Remove the assignment and save to restore the INI shortcut and light behavior. Other INI shortcuts leave the light under normal device control.

SAD stores the assignment in `StarfieldDualSense.toml`. If Spacetime or its compatibility patch is disabled, SAD keeps the saved assignment as unavailable and restores it when the action registers again.

## Building from source

Use PowerShell 7 on Windows with Visual Studio C++ x64 build tools and the Windows SDK. Run from the project root.

```powershell
.\build.ps1
```

The script runs the controller, menu and indicator tests, compiles the x64 DLL, checks the release metadata and prints the SHA-256 hash. The two output files are in `dist\SFSE\Plugins`. The script leaves installed mods alone.

To check the staged files again without compiling, run `.\build.ps1 -VerifyOnly`. Add `-InstalledDll "C:\path\to\Spacetime_DualSenseCompatibility.dll"` to compare an installed DLL with the staged copy.

For an optional read-only check against the original Spacetime release, use Python with `pefile` installed.

```powershell
python .\tests\reference.py "C:\path\to\BulletTimeNative.dll" .\dist\SFSE\Plugins\Spacetime_DualSenseCompatibility.dll
```

## Troubleshooting

After closing Starfield, check `Documents\My Games\Starfield\SFSE\Logs\Spacetime_DualSenseCompatibility.log`. Look for `Spacetime DualSense Compatibility v1.0.1` followed by the controller connection and optional SAD registration status. If the installed Spacetime DLL differs from the supported build, the patch stays inactive and logs the reason.

## Credits

[Spacetime](https://www.nexusmods.com/starfield/mods/19145) by Singularis. Compatibility patch by VexenDeimos.
