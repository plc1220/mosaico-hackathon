# Lumo OS for ESP-Mosaico

![Little Explorer: Discover. Learn. Grow. An owl and its friends gather on a sunny windowsill beside a camera and a stamp passport.](docs/little-explorer-banner.png)

Lumo OS turns the Mosaico's 480 × 480 display into a small windowsill for learning and play. Little Explorer brings offline lessons to the board, while a computer companion adds photo discovery, an album and a passport. Pip is a companion character with an Agora voice integration.

<p align="center">
  <img src="docs/launcher.gif" alt="Lumo OS home screen, with a butterfly moving across the windowsill" width="360">
</p>

## What it does

- Runs as a touch interface on ESP-Mosaico, with Daybreak and Dusk themes.
- Opens Little Explorer, quiet wallpaper view, a community app store, settings and music.
- Includes offline math, language and science lessons in Little Explorer.
- Connects the board to a desktop companion for photo discovery, an album and a passport.
- Adds Pip, an animated windowsill sparrow with Agora voice support. End-to-end live voice validation is still pending.

## Screens

<p align="center">
  <img src="docs/launcher.png" alt="Lumo OS home screen" width="220">
  <img src="docs/store.png" alt="Lumo OS community app store" width="220">
  <img src="docs/settings.png" alt="Lumo OS settings" width="220">
</p>

The animated Pip player is shown here:

<p align="center">
  <img src="docs/emote-player.gif" alt="Pip's animated expressions in the emote player" width="300">
</p>

## Project files

The firmware, desktop companion, catalog, tools and documentation are at the repository root. [`DEVELOPMENT.md`](DEVELOPMENT.md) has board, companion, build and simulator instructions.

The repository includes the project source, dependency lockfile and demonstration images. It leaves out cloned SDK repositories, downloaded managed components, build output, firmware bundles, local device backups and credentials. Building requires the Mosaico Vibe Mode toolkit and its ESP-IDF, BSP and utility dependencies.
