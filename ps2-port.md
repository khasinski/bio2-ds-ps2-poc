# bio2-ds-ps2-poc

This fork builds Resident Evil 2 Dual Shock Version as a native PlayStation 2 program. It uses MeganGrass's decompilation for the game logic and reads room data, models, textures, sound banks and movies from the player's original US Dual Shock disc. The port started from upstream commit `ca10f55`. [Original project](https://github.com/MeganGrass/bio2-ds/tree/ca10f5556fd8883cfb51d1ee3a70499aaa0eb624)

## What changed

- **Game code and memory.** The PS2 build compiles the game and its overlays into an Emotion Engine executable. Local compatibility headers in `ps2/include/psyq/` preserve PS1 packet and structure layouts. The PS2 build uses PS2SDK and requires no Sony PSY-Q installation. A compatibility layer implements the PSY-Q calls used by the game, maps PS1 RAM and scratchpad addresses to EE storage, and dispatches overlay entry points to linked code. Source changes adapt address handling, assembly helpers and include paths to the PS2 toolchain.
- **Graphics and geometry.** The renderer translates PS1 ordering tables and GPU packets into Graphics Synthesizer commands. R5900 packed integer instructions accelerate geometry transforms. When the game swaps buffers, the GS switches the visible page before the next background upload. This keeps the previous frame's characters visible while the next frame is being drawn.
- **Frame timing.** The port counts NTSC vertical blanks. A two-field game update includes time already spent drawing. On Leon's opening street, this brought gameplay from about 20 to 30 FPS in PCSX2.
- **Movies.** The port reads STR frames from the original data track, uses VU0 for the inverse discrete cosine transform, and decodes directly into a surface for GS upload. The disc timestamps pace playback. Leon's 30 FPS intro went from about 6 FPS to approximately its original rate in PCSX2.
- **Sound.** SPU2 core 0 plays the game's 24 ADPCM voices from VAG banks. The EE advances SEQ music events. Movie and other XA streams are decoded on the EE and sent through audsrv to SPU2 core 1.
- **Controllers and saves.** The port reads PS2 pads and stores the game's two logical PS1 cards as 128 KiB images under `mc0:/BIO2/`. It pairs the ROM memory-card manager with PS2SDK's embedded `mcserv-old` module. This fixed a hang at card selection when loading an existing Leon save.
- **Build and disc access.** Docker supplies the PS2SDK toolchain. The ISO packager writes a PS2 boot configuration, the native ELF and the supplied data track. The game reads the track through the PS2 CD/DVD drive interface. Developers can also boot the ELF and supply the track through HostFS.

## Build and run

Install Docker. Building a bootable ISO also requires `mkisofs` on the host. From the repository root, choose the disc that matches your raw 2352-byte Track 1 BIN.

```sh
# Leon (Disc 1)
ps2/make_iso.sh 1 "/path/to/Leon (Track 1).bin"

# Claire (Disc 2)
ps2/make_iso.sh 2 "/path/to/Claire (Track 1).bin"
```

Open the resulting `build/ps2/bio2-disc1.iso` or `build/ps2/bio2-disc2.iso` in PCSX2 with your own PS2 BIOS. To compile just the executable, run `ps2/build.sh DISC=1 elf` or `ps2/build.sh DISC=2 elf`.

The build reads the 118 game compile recipes directly from the upstream Makefile, including per-overlay defines. For profiling, crash reports and function tracing, use `ps2/build.sh DEBUG=1 elf` (all game functions) or `ps2/build.sh TRACE=1 elf` (selected units). Their default outputs are under `build/ps2/DISC1/debug/` and `build/ps2/DISC1/trace/` for Leon.

## Proof-of-concept status

Both disc configurations build. Runtime testing used Leon's disc in PCSX2 and covered the opening movie with stereo audio, entering the first room, passing through the door to Kendo's shop, and loading an existing Leon save. A ten-second test on the burning street recorded 300 game frames in 600 NTSC fields. Across 250 sampled background uploads there, the renderer always wrote to the back buffer.

Claire's runtime, physical PS2 hardware and complete playthroughs remain unverified. The measurements above describe the tested scenes.
