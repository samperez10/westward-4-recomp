# Westward IV: All Aboard! for Android

Native **Android ARM64** port of **Westward IV: All Aboard!** (2009, Sandlot Games), built for touch play with hardware 3D visuals, original OpenAL audio, all **3 built-in Sandbox maps**, and authentic Sandlot HUD touch controls.

> **[Download Latest Android APK (`arm64-v8a`)](https://github.com/samperez10/westward-4-recomp/releases/tag/latest-apk)** · **[Report an Issue](https://github.com/samperez10/westward-4-recomp/issues/new)**

---

## Project Status

- **Status:** **Playable (`v1.0.1`)**
- **What's Working:** Full campaign & towns, railroad & train station management, hero selection (*Anne Turner*, *Henry Turner*), saving/loading, all 3 Sandbox maps (*Woodland Walk*, *Red Rock East*, *Mt Snow*), 3D graphics (Classic 4:3, Wide 16:9, Full Wide), music & 3D audio, touch controls, floating soft keyboard, and experimental USB/Bluetooth mouse & keyboard forwarding.
- **Found a Bug?** Please [open an issue](https://github.com/samperez10/westward-4-recomp/issues/new) with your **device model**, **Android version**, **steps to reproduce**, and any trace from the built-in **Crash Report** dialog (if shown).

---

## Preview

| 3D Main Menu | Town Gameplay |
| :---: | :---: |
| <img src="docs/screenshots/main_menu.jpg" alt="Westward IV Android 3D Main Menu" height="220" /> | <img src="docs/screenshots/gameplay.jpg" alt="Westward IV Android 3D Gameplay" height="220" /> |

---

## Features

- **Full Campaign + 3 Sandbox Maps:** Complete retail game including railroads, train stations, deputies, shops, and 70+ missions plus *Woodland Walk*, *Red Rock East*, and *Mt Snow*.
- **Display & Performance Modes:** Hardware GLES2 rendering in **Classic 4:3** (default), **Wide 16:9**, and **Full Wide** (Hor+ in-game, unstretched 4:3 menus), optional **Performance Mode (75% scale)**, and clean minimize/resume recovery.
- **Sandlot HUD Touch Controls:** Authentic wooden plaques and a riveted locomotive **360° Compass Camera Pad** shown only during active gameplay, adapting automatically across all view modes with Android edge-gesture exclusion.
- **2-Step Building Placement & Rotation:** Drag to position blueprints without accidental placement, rotate buildings via **`ROT`** (`R`), then confirm with **`PLACE`** or **`CANCEL`**.
- **Right-Edge Quick Menu (`‹`) & Back Tab (`↩`):** Instant access to View Mode, Performance Mode, Touch Pad, 2-Finger Mode (Pan / Orbit), Cam Speed, FPS Counter, Controls & Help, and `ESC` / Back.
- **Floating Soft Keyboard & External Peripherals:** Floating input bar above the Android keyboard for profile/save names, plus experimental USB/Bluetooth mouse & keyboard forwarding (`WASD`/Arrows, `Space`+Mouse orbit, `R`, `B`, `F1`–`F6`).

---

## Controls

- **1-Finger Tap / Drag:** Select heroes, citizens, buildings, train panels, or HUD buttons; drag to lasso-select or preview building placement.
- **Left Compass Pad:** Smooth 360° analog camera pan independent of unit commands.
- **2-Finger Drag / Pinch / Quick Tap:** Pan map (or 3D Camera Orbit via Quick Menu), zoom in/out, or Right-Click.
- **`ORDER` / `PLACE`:** Tap once for a single Right-Click order; **long-press** while a unit is selected to lock continuous orders (emerald ring) until focus is lost or tapped again.
- **`SHIFT` / `CANCEL`:** Multi-select modifier (or cancel building placement).
- **`HERO` (`F1`) & `ROT` (`R`):** Jump to Hero, and rotate buildings before placement.
- **Back (`↩` Tab or System Back):** Close keyboard/drawer, open in-game menu (`ESC`), or exit from the Main Menu.

---

## Download & Install

1. Download **`westward4-arm64.apk`** from the [latest release](https://github.com/samperez10/westward-4-recomp/releases/tag/latest-apk).
2. Install on any **Android ARM64 (`arm64-v8a`)** device (Android 8.0+).
3. Launch and play—no extra files or emulators required.

---

## Legal / Assets Notice

This repository contains **zero** copyrighted retail game files (`*.exe`, `*.dll`, `*.ww4`, `*.data`, `*.dso`). Building from source requires your own legally owned Windows copy of *Westward IV: All Aboard!*.
