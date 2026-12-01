# OverchargeStack

A Deep Rock Galactic mod that adds each blue pickaxe overcharge canister's full duration to the time remaining. From two layers onward, it shows a count on the stock HUD icon or the Status Effect Duration Indicator 1.7.0 icon.

[Download the latest release ZIP](https://github.com/LostPatrol/OverchargeStack/releases/latest) and install it with a DRG mod loader that supports `InitCave`. Only the host needs it for duration stacking. Clients who also install it can see their own layer count.

When upgrading, remove the previous installation before importing the replacement ZIP.

To build from source, use `scripts/Build-Pak.ps1` with PowerShell 7.4+, Unreal Engine 4.27.2, a Windows C++ toolchain, and [UAssetAPI 1.1.0](https://github.com/atenfyr/UAssetAPI/releases/tag/v1.1.0).
