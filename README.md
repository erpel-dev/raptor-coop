# Raptor
Based on the reverse-engineered codebase from Raptor Call Of The Shadows by nukeykt
Added local coop option, can be toggled in GAME OPTIONS

## Media

<img width="780" height="589" alt="image" src="https://github.com/user-attachments/assets/333f3aed-bb3d-4f53-a603-3a0540295592" />


## Information
Original Raptor Call Of The Shadows author Scott Host is working on a new modernized version of the classic called Raptor Remixed. If you are a Raptor fan it would be cool if you would support the project on Kickstarter. For more information visit [www.mking.com](https://www.mking.com)

## Quick start
Automated release archives are available for Linux, Windows and macOS. Android can be built manually.
To download the latest release build for your platform, click [Download](https://github.com/erpel-dev/raptor-coop/releases/latest).
Extract the downloaded archive and follow START-HERE.txt. Windows archives include SDL2; Linux needs SDL2 and ALSA runtime packages. macOS archives bundle SDL2 and are ad-hoc signed, without notarization.
You then need to obtain the assets (GLB files) of the shareware or full version 1.2 or higher yourself and copy them into the installation directory or the external system specific directory.
That's it now Raptor is ready to play.
For those who want to build themselves or who want more configuration information, continue below otherwise you're done here.

## Installing
You need the original assets (GLB files) from Raptor Call Of The Shadows shareware or full version 1.2 or higher.
Important: No older versions before 1.2 are compatible! You have to take care of these files yourself.  
The assets can be loaded from the current working directory (Raptor directory) or from the external system specific directory. 
**Please note that the release build version 0.8.0 does not support the external system specific directory and manages all assets, config and save files in the current working directory.** 
The external system specific directories are the following: 
```
 Windows: Users\Username\AppData\Roaming\Raptor\  
 Linux: ~/.local/share/Raptor/
 macOS: ~/Library/Application Support/Raptor/
 Android: storage/emulated/0/Android/data/com.raptor.skynettx/files/
```
The config file `SETUP.INI` and the save files are also loaded and saved in these folders. 
On other systems that are not officially supported, the Raptor directory is used for loading and saving the config file and the save files. 
Copy the `raptor.exe` (Windows) or `raptor` (Linux or macOS) from build directory to Raptor directory. 
Under Windows copy the file `SDL.dll` from `include\SDL2-devel-2.28.2-VC\SDL2-2.28.2\lib\x86\` for 32 bit installation or for 64 bit installation from 
`include\SDL2-devel-2.28.2-VC\SDL2-2.28.2\lib\x64\` to Raptor directory. 
Under Linux install lib-sdl2 from the packagemanager of your respective distro. When you use macOS install lib-sdl2 from dmg or from a packagemanager like brew etc. 
On an Android device, the APK can be installed via your preferred file manager. 
### Missing assets / shareware download 
Original GLB assets are **not** bundled with Raptor (licensing). If they are missing at startup, desktop builds show a dialog that lets you: 
1. **Download shareware** — fetches the DOS Games Archive shareware zip and installs `FILE0000.GLB` / `FILE0001.GLB` into the Raptor data directory 
2. **View download page** — opens https://www.dosgamesarchive.com/download/raptor-call-of-the-shadows 
3. **Quit** 
For non-interactive installs you can set `RAPTOR_AUTO_FETCH_ASSETS=1`. 
### Shareware 
Copy the following files to Raptor or external system specific directory: 
```
FILE0000.GLB  
FILE0001.GLB  
```
### Full version
Copy the following files to Raptor or external system specific directory:  
```
FILE0000.GLB  
FILE0001.GLB  
FILE0002.GLB  
FILE0003.GLB  
FILE0004.GLB  
```
### Configuration
Raptor has a built-in setup that can be used for configuration at startup.
If you do not run the setup on the first start, a default configuration under Windows, Linux, macOS and Android is applied.
Alternatively, `SETUP.INI` can also be edited manually as follows.
Copy the `SETUP(ADLIB).INI` or the `SETUP(MIDI).INI` (MIDI is currently not supported on Android) file from build directory to external system specific directory (Windows, Linux, macOS and Android) or Raptor directory (only systems that are not officially supported) and rename it to `SETUP.INI`.  
For MIDI support via TinySoundFont (currently not supported on Android), you need a GM-compatible soundfont in SF2 format, e.g., FluidR3_GM.sf2.
You can specify the path to the soundfont in the `SETUP.INI` file:  
`SoundFont=SoundFont.sf2`  
To play with one of the following input devices set `Control=0` under the [Setup] section in the `SETUP.INI` file to:  
`Control=0` Keyboard  
`Control=1` Mouse  
`Control=2` Joystick (Game Controller)  
Haptic (Game Controller rumble support) can be switched off or on under the [Setup] section in the `SETUP.INI` file:  
`Haptic=0`  
`Haptic=1`  
If you want to turn off the menu pointer control via the joystick in mode `Control=2` and enable the new joystick menu control in all 
input modes, set under the [Setup] section in the `SETUP.INI` file:  
`joy_ipt_MenuNew=0`  
`joy_ipt_MenuNew=1`  
System MIDI support (Windows Multimedia, Linux ALSA, macOS CoreAudio and macOS CoreMIDI) can be switched off or on in the [Setup] section in the `SETUP.INI` file:  
`sys_midi=0`  
`sys_midi=1`  
For Windows Multimedia under Windows, the MIDI device is set under the [Setup] section in `SETUP.INI` file:  
`winmm_mpu_device=0`  
Client and port for ALSA MIDI under Linux, is set under the [Setup] section in the `SETUP.INI` file:  
`alsa_output_client=128`  
`alsa_output_port=0`  
To use a software synthesizer with ALSA MIDI, install for example timidity and soundfont-fluid from the packagemanager of your distro.  
CoreAudio support on macOS with software synthesizer DLS synth can be switched off or on under the [Setup] section in the `SETUP.INI` file:  
`core_dls_synth=0`  
`core_dls_synth=1`  
If you want to use CoreMIDI under macOS, `core_dls_synth=0` must be switched off in the `SETUP.INI` file.  
You can set the CoreMIDI port under the [Setup] section in the `SETUP.INI` file as follows:  
`core_midi_port=0`  
To display the text mode ending screen after the game quits in fullscreen mode set under the [Video] section in the `SETUP.INI` file:  
`txt_fullscreen=0`  
`txt_fullscreen=1`  
To disable or enable the display of the setup at startup set under the [Setup] section in the `SETUP.INI` file:  
`setup_menu=0`  
`setup_menu=1`  

## Local co-op
Enable **CO-OP ON** in GAME OPTIONS, or set `Coop=1` under `[Setup]` in `SETUP.INI`.
P1 has a red ship; P2 has a yellow ship. With keyboard controls, the defaults are:

| Action | P1 | P2 |
| --- | --- | --- |
| Move | Arrow keys | WASD |
| Fire | Right Ctrl or Enter | Left Ctrl |
| Cycle shared special weapon | Right Alt | Left Alt |
| Mega bomb | Space | M |

P1 movement and mega-bomb bindings follow the keyboard configuration. In co-op,
P1 fire and weapon cycling use the right-side keys above. P2's keyboard bindings
are fixed. With keyboard or mouse selected for P1, the first gamepad controls P2;
with gamepad selected for P1, P2 uses the second gamepad, falling back to WASD.
Because Enter and Alt are game keys, Alt+Enter does not toggle fullscreen during a
co-op mission; use it from the menus or while paused. With rumble enabled, only the
controller of the ship that was hit rumbles.
On Windows with an international layout, Right Alt is AltGr, which Windows also
reports as Left Ctrl; P2's Left Ctrl fire is therefore ignored while Right Alt is held.

Weapons, ammunition, selected special weapon and score are shared. Either player
can cycle the weapon; simultaneous presses change it once. Normal shield energy and health pickups
are per player, except for the shared super-shield. Overlapping ships give a health
pickup to the most injured eligible ship; a pickup stays available if neither ship
can use it. Idle shield regeneration heals
each living ship on difficulties that support it. A destroyed ship sits out the
rest of the mission. All surviving ships fly out together at mission end; the next
mission restores both ships using the surviving
ship's shield level. The right shield bar shows P1 and the left shows P2. While the
shared super-shield is active, it appears as a thinner blue bar on the outside of both.

## LAN co-op (two devices)
Two devices on the same network play co-op together: PCs running Linux, Windows or
macOS, Android phones and tablets, in any mix. The **host** plays P1 and owns
the campaign: pilot, hangar, store and saves. The **guest** plays P2 in every
mission the host starts. Both PCs need the same Raptor version and the same game
data files; a mismatch is refused with a message.

Turn it on in Setup under **Additional Features > LAN Co-op** (Mode: Host or Join),
or start Raptor from the command line:

| Option | Meaning |
| --- | --- |
| `-host` | Host a LAN game |
| `-join [address[:port]]` | Join a host; without an address, search the LAN |
| `-port N` | UDP port (default 7311) |
| `-netdelay N` | Input delay in game frames, 1 to 6 (default 1) |
| `-name NAME` | Your name, shown to the other player |

The same settings live in `SETUP.INI` under `[Setup]` as `LanMode` (0 off, 1 host,
2 join), `LanAddress`, `LanPort`, `LanDelay` and `LanName`. Each command-line option
overrides only its own setting, so `-name Alice` keeps a saved `LanMode`.

- **Joining:** the host plays as usual. At each mission start it shows *Waiting for
  player 2* with the address to join; Esc plays that mission alone, with one ship
  even if local co-op is on. The guest goes
  straight to a connecting screen and joins at the host's next mission start, then
  waits there between missions. If a host refuses, the guest sees why and keeps
  trying; when searching the LAN, another host can still accept it.
- **Controls:** each player uses their own PC's full single-player controls, so the
  shared-keyboard limits of local co-op don't apply. A white tick above a shield
  bar marks your own ship's side.
- **In a mission:** P or Start pauses both PCs and either player resumes. Esc or
  Back asks both players *Abort mission?*. Number keys pick the shared special
  weapon on both PCs. F1 help, cheat keys and god mode are off.
- **Android:** Back stands for Esc and a tap for "press a key" on the LAN screens.
  Searching the LAN works on Wi-Fi (Raptor holds Android's multicast lock while
  LAN co-op is on); if it finds nothing, type the host's address in Setup. Android
  stops a game in the background, so switching away from Raptor for more than a
  few seconds during a mission ends it as a lost connection.
- **Network:** UDP port 7311 by default; the host's firewall must allow it. Play is
  meant for a local network, not the internet. Each frame of input delay is about
  43 ms; raise `LanDelay` only if play stutters on Wi-Fi.
- **Problems:** if the connection drops or the two games ever disagree (they compare
  a checksum of the game state twice a second, and once more before a finished
  mission counts), the mission ends on both PCs with a message. The host keeps its campaign and the guest rejoins at the next mission.
- **Not yet supported:** more than two players, joining a mission already
  running, and recording demos of LAN games.

## Build
The project supports the compilers msvc, gcc and clang.  
When you have installed git on your system you can clone the repository by type in `git clone https://github.com/erpel-dev/raptor-coop.git`.
The following steps apply to Windows, Linux, and macOS. For Android, please continue reading in the Android section.
CMake 3.16 or newer is required to generate project files or makefiles.
In the root of the repository type:
```
mkdir build
cd build
```
Subsequently, a project file of your choice or a makefile can be generated using CMake.
`-DCMAKE_BUILD_TYPE=Release` can be replaced with `-DCMAKE_BUILD_TYPE=Debug` for Debug or Release configuration.

### Windows
A project file for Visual Studio 2022 is created as follows:
```
# 32 bit
cmake -G "Visual Studio 17" -DCMAKE_BUILD_TYPE=Release -A Win32 ..
# or 64 bit
cmake -G "Visual Studio 17" -DCMAKE_BUILD_TYPE=Release -A x64 ..
```
A project file for CodeBlocks:
```
cmake -G "CodeBlocks - Unix Makefiles" -DCMAKE_BUILD_TYPE=Release ..
```
Or a makefile:
```
cmake -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release ..
```
The project can then be built using your preferred IDE or Make.
If you build using Make, type:
```
make
```

### Linux
Please remember to install the required dependencies lib-sdl2. In some distros there is an extra libsdl2-dev package like Debian or Ubuntu.  
To build for the native system architecture, type the following:
```
cmake -DCMAKE_BUILD_TYPE=Release ..
```
Or, to force a 32-bit build on a 64-bit multilib system, type:
```
cmake -DCMAKE_CXX_FLAGS=-m32 -DCMAKE_C_FLAGS=-m32 -DCMAKE_BUILD_TYPE=Release ..
```
Then type in the following:
```
make
```
Or run the interactive Linux build script (native and/or Flatpak): 
```
./linuxbuild.sh
```
#### Flatpak 
There is no published Flathub package yet. This repository includes an in-tree Flatpak manifest at `pkg/flatpak/io.github.erpel_dev.Raptor.yml`. 
Requirements: `flatpak`, `flatpak-builder`, and the Freedesktop 25.08 SDK (`org.freedesktop.Sdk//25.08`). 
```
./linuxbuild.sh   # choose option 2 or 3
# or:
flatpak-builder --user --install --force-clean build-flatpak pkg/flatpak/io.github.erpel_dev.Raptor.yml
flatpak run io.github.erpel_dev.Raptor
```
Place the original GLB assets in: 
`~/.var/app/io.github.erpel_dev.Raptor/data/Raptor/`

### macOS
Install the required dependencies lib-sdl2. Replace `-DCMAKE_OSX_ARCHITECTURES=x86_64` with `-DCMAKE_OSX_ARCHITECTURES=arm64` to define the target architecture.
Type in:
```
cmake -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_BUILD_TYPE=Release ..
make 
```
Alternatively, an Xcode project file can also be created:
```
cmake -G "Xcode" -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_BUILD_TYPE=Release ..
```

### Android
Make sure CMake is installed in your Android Studio environment.
If this is the case, open the `android\` project folder in Android Studio and build the APK.

## License
Raptor is licensed under the [GPLv2](https://github.com/skynettx/raptor/blob/master/LICENSE) or later.  
Raptor for Android is licensed under the [GPLv3](https://github.com/skynettx/raptor/blob/master/pkg/android/license/LICENSE) to be compatible with Apache 2.0 licensed libraries.

## FAQ
1. No audio under Linux:  
Make sure you get all the necessary ALSA and or PulseAudio dependencies from the packagemanager of your distro. 
2. Where can i change the video settings:  
The video settings can be set in the config file `SETUP.INI`. To toggle fullscreen mode on edit under the [Video] section `fullscreen=0`
to `fullscreen=1`. Or aspect ratio mode off `aspect_ratio_correct=1` to `aspect_ratio_correct=0`. 

## Thanks
Special thanks to [nukeykt](https://github.com/nukeykt) and [wel97459](https://github.com/wel97459) for their great work on the reconstructed source code.
Big thanks to [Scott Host](https://www.mking.com) for his great support.
Also many thanks to [schellingb](https://github.com/schellingb) for the great TinySoundFont library and to all contributors from the
[chocolate-doom project](https://github.com/chocolate-doom) for the awesome libtextscreen.


 





## Regression tests
On Linux with SDL2 2.0.14 or newer and the normal build dependencies installed:

```sh
cmake -S . -B build -DRAPTOR_BUILD_TESTS=ON
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
```

The tests exercise input, virtual controller disconnect/reconnect, replay state,
shared weapon actions, laser interception, health pickup fairness, per-player
damage, shield regeneration and squad exits without GLB assets, a display or
audio hardware.
LAN co-op tests cover the packet format, the lockstep engine under packet loss,
duplication and reordering, real UDP on loopback, and two processes playing a game
against each other (pause, abort, desync, disconnect). The two-process tests need
`fork()` and are skipped on Windows. A fixed simulation must produce the same state
digest on every machine, which is what lets x86 PCs and ARM phones play together.

## CI and releases
GitHub Actions builds Linux, Windows x64 and macOS on pushes and pull requests.
Linux runs the co-op regression suite with the setup menu both enabled and disabled,
and again on ARM64. An Android debug APK is built as well.
Tests use virtual controllers and require no proprietary assets or display.
Build archives are available as workflow artifacts.

To publish a release, update `VERSION`, `src/rapver.h`, Windows resource versions
and Flatpak release metadata, and add `docs/releases/v<VERSION>.md`. Push the
commit, then an annotated `v<VERSION>` tag. The tag must match `VERSION`.
The workflow publishes a GitHub release with all three desktop archives and
SHA-256 checksums only after every build and regression job succeeds.
It uses the built-in GitHub token; no additional release secret is needed.
Original GLB assets are excluded from the archives.
