<!-- Describe the mod, game compatibility, installation, and source builds. -->
# OverchargeStack

[![Latest release](https://img.shields.io/github/v/release/LostPatrol/OverchargeStack?label=release&color=58a6ff&logo=github)](https://github.com/LostPatrol/OverchargeStack/releases/latest)
[![GitHub stars](https://img.shields.io/github/stars/LostPatrol/OverchargeStack?style=flat&label=GitHub%20stars&color=2ea043)](https://github.com/LostPatrol/OverchargeStack/stargazers)
[![Subscribe on mod.io](https://img.shields.io/badge/mod.io-subscribe-00b0b9)](https://mod.io/g/drg/m/overcharge-stack)
[![MIT license](https://img.shields.io/github/license/LostPatrol/OverchargeStack?color=97ca00)](LICENSE)

![OverchargeStack cover showing blue overcharge canisters and a ×5 HUD badge](assets/cover.png)

Each blue overcharge canister adds its full duration to the time remaining, so pickaxe power attacks recharge faster for longer in **Deep Rock Galactic**.

**[Download the latest release ZIP](https://github.com/LostPatrol/OverchargeStack/releases/latest)** · [mod.io](https://mod.io/g/drg/m/overcharge-stack)

## Game version

OverchargeStack 1.3.0 targets Season 07 on Steam build `27111607`. For Steam build `26107973`, use [OverchargeStack 1.2.0](https://github.com/LostPatrol/OverchargeStack/releases/tag/v1.2.0). Each release preserves the original blue canister data from its target game build.

## Multiplayer and HUD

- Only the host needs the mod for canister durations to stack for the team.
- Players who install the mod see their own layer count from `×2` onward when the host runs it. The badge works with the stock HUD and Status Effect Duration Indicator 1.7.0.

## Install with MintCat

1. Choose **Add Mod → Local** and select the downloaded ZIP.
2. Enable **OverchargeStack** and save your profile to install it.

When upgrading, remove the previous installation before importing the new ZIP. [MintCat documentation](https://www.mintcat.work/docs/)

## Build from source

Run [`scripts/Build-Pak.ps1`](scripts/Build-Pak.ps1) with the original `FSD-WindowsNoEditor.pak` from the target game build, PowerShell 7.4+, Unreal Engine 4.27.2, a Windows C++ toolchain, and [UAssetAPI 1.1.0](https://github.com/atenfyr/UAssetAPI/releases/tag/v1.1.0).

## Copyright and licensing

The original mod code and documentation are licensed under the [MIT License](LICENSE). Deep Rock Galactic and its game assets, including those shown on the cover or included in the Pak, belong to their respective rights holders.
