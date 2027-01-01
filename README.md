
# Kirstens Viewer S24.9: a third-party Second Life viewer for Windows with native DirectX 11

**Kirstens Viewer S24.9, codename Eldr, Beta Build 5374, is an independent, open-source Second Life viewer for Windows, developed by Kirstenlee Cinquetti, with a native DirectX 11 renderer, a redesigned interface in 12 additional languages and optional RLVa support. It is not affiliated with or endorsed by Linden Lab.**

> 🧪 **S24.9 Beta is the current release** (version 27.1). It is feature rich, but as a Beta rough edges may remain. Bugs? Use **Help, Report Bug** in the viewer.

---

<p align="center">
     <img src="https://img.shields.io/badge/beta-S24.9-blueviolet.svg" alt="S24.9 Beta">
     <img src="https://img.shields.io/badge/build-5374-green.svg" alt="Build 5374">
     <img src="https://img.shields.io/badge/platform-Windows-blue.svg" alt="Platform">
     <img src="https://img.shields.io/badge/standard-C%2B%2B23-orange.svg" alt="C++23">
     <img src="https://img.shields.io/badge/renderer-DirectX%2011-9cf.svg" alt="DirectX 11">
</p>

---

## 🖥️ About This Viewer

Kirstens Viewer is a maintained fork of the official Second Life Viewer. It prioritizes fidelity, performance and compatibility with modern Windows systems, and is aimed at high-end PCs and technical users. It **requires a CPU with AVX2** and is built for modern multi-core processors.

---

## 🆕 New in S24.9 Beta: Build 5001 to 5374

#### 🎬 Film and machinima (new)

- **Lip sync for mesh heads**, driven by voice, microphone or computer sound, with vowel and consonant shapes and its own settings window.
- **Green screen mode** with green, blue, own colour, login scene and three animated backdrops: space station, inside the computer and code fall.
- **Timecode overlay** with slate and clapper, and **OBS Studio recording control** with timecode follow and take file names.
- **Smooth Animation**, animation speed and slow motion controls, even in long sessions.

#### 📸 Snapshots

- **True high resolution snapshots**, with reflections kept and large shots cropped, not stretched.
- **3D snapshots** as anaglyph or side by side.
- **EXR + PNG** saving, Lanczos downscaling, a **Raw pixels** switch and a faster preview for large shots.
- **360 snapshots** save to your snapshot folder or Pictures.

#### 🎨 A native DirectX 11 renderer

- **Screen-Space Reflections reworked:** the ray is walked a pixel at a time with an exact depth test, so thin objects and far hits hold together, with one steady ray, roughness blur and new reach, shape and look controls.
- Reflections blend the avatar reflection cube into the sky probe without a hard edge.
- **Experimental GPU JPEG 2000 texture decode** (OpenCL), off by default, in KVTweaks, feeding BC7 straight from graphics memory.
- **Automatic alpha masking** analyses textures and draws cut-outs as masks, and clicks pass through transparent parts of textures.
- A restructured DirectX layer: render code split, renamed and cleared of OpenGL leftovers.
- **Steadier sun shadows** while the camera moves or turns.
- Better **ambient occlusion**, depth of field through see-through hair, and an SSAO strength slider that now works.
- Projector and local lights no longer vanish with shadows off or the camera outside their reach.
- Your head shows in mirrors while in mouselook, and fewer shader recompiles when settings change.
- Many **sky, water and environment** fixes: altitude skies, experiences, parcels and saved personal environments.

#### 🪟 A rebuilt interface

- **Theme Studio:** one window to create, tune, import and export themes, including **light themes**, with a theme list in Preferences. It replaces the old skins and the Color Settings editor.
- **Window frames** with a design per window, frosted blur, and merged or absent title bars.
- Buttons, menus, drop-downs, pop-ups, sliders, scroll bars and check boxes are now drawn by the viewer, sharp at any UI scale.
- A **right-click ring menu** in Glass, Starship and Cyber styles with type to find, and the classic menu kept.
- **Top bar islands:** the 3D world runs behind a see-through menu strip.
- **One Environment window** for sky and water editing, quick lighting, the day cycle timeline and applying to parcel or region, with import, export and pop-out.
- A new Eldr login screen with an ember grid and new music. **Dutch** added.
- Themes **Aero24** (default), **Marine**, **Dazzle** and **Midnight**, with themed window buttons.
- Redesigned **Search** and **About Land** windows.
- A fourth interface sound theme, **Musical**, made from violin and marimba notes.

#### ⚡ Performance

- Faster texture decoding, using AVX2, with identical output.
- A better **BC7 compression queue:** superseded jobs are cancelled, the largest textures go first, memory is capped and quitting no longer waits on the backlog.
- Objects no longer pop in and out while the camera moves, and terrain no longer flickers while zooming.
- Fixed a crash in transparent object sorting, linksets lost from the object cache, and many smaller faults across water, sky, terrain, grass, trees, particles, sound and networking.
- **Text is drawn in batches** instead of one letter at a time.
- Chat spam no longer drops the frame rate.

#### 🧰 Tools and personal touches

- **Save as mesh file:** export your own prim linksets as a Collada mesh for upload, with texture alignment and lower detail files.
- **Reload Avatar**, and missing attachments in crowds are asked for again.
- **Auto height** in hover height keeps footwear on the floor.
- Optional **mipmaps for web and video media**; music streams no longer start with a burst at full volume.
- Per-axis **game controller response curves** and many controller fixes.
- Adjustable grass height in S24 Engine.
- Texture console shows GPU-decoded and RAM-cached textures.
- Your own lighting, sky and water are kept after a relog.
- Avatar limit sliders keep their saved values.

#### 🛠️ Stability and safety

- A thorough hardening pass over **login, quitting, crash reporting and caches**, and thread safety fixes for avatars and animation.
- Stricter checks on meshes, materials, animations and object data from the network.
- Web media can no longer start downloads or other outside actions, and you choose which address types parcel and object media may open.
- **Voice** retries, logouts and dropped calls reworked.
- A second viewer leaves your shared cache alone.

#### 🔄 Fixes from Linden Lab

- A large set of **upstream fixes** backported and adapted for DirectX 11: crashes, inventory, voice, groups, materials, terrain, mirrors, ground sit and GLB uploads.

#### 📦 Under the hood

- **FMOD Studio 2.04.01**, freshly rebuilt libraries and shader pack.
- Plenty of dead code and unused files retired.

---

## ✨ Highlights

#### 🎨 A native DirectX 11 renderer

- Written for **Direct3D 11** with its own HLSL shaders. OpenGL is fully retired.
- Deferred rendering with PBR and legacy materials, sun, spotlight and optional point-light shadows, SSAO, glow and raymarched volumetric sunlight.
- Reflection probes with an avatar-centred Master Reflection Cube, Screen-Space Reflections and hero-probe mirrors.
- FXAA, SMAA, Contrast Adaptive Sharpening, optional **AMD FSR1** upscaling and BC7 texture compression.
- AMD AGS, NVIDIA NVAPI and NVIDIA Reflex support, with precompiled shaders shipped in the box.
- Real constellations, nebulae, shooting stars, extra cloud layers and deeper water controls.

#### 🪟 A rebuilt interface

- An animated night-sky login screen with live grid information and ambient music.
- **S24 Preferences**, including keyboard and game controller pages.
- **S24 Engine** for fine tuning, with its own in-viewer guide.
- Redesigned inventory, building, land, people, profile, conversations, search, marketplace, world map, camera and appearance windows.
- **Snapshot Studio**, and **pop-out windows** that put inventory, chats, maps, build tools and more on your desktop.
- Themes with effects, interface sound themes, and S24 windows in 12 languages besides English: Danish, German, Spanish, French, Italian, Japanese, Polish, Portuguese, Russian, Turkish, Traditional Chinese and Dutch.

#### ⚡ Performance

- Frame pacing throughout: flip-model presentation, low-latency input and per-frame work cut across the viewer.
- Threaded network receive, off-thread texture creation and threaded avatar motion for busy places.
- An optional **persistent RAM texture cache** that is warm again at your next log in.
- Windows CPU Sets core reservation, aware of AMD X3D processors.

#### 🧰 Tools and personal touches

- **KV Statistics**, **S24 Tune-Up**, **KV Blackbox** stutter recorder and **KV Bench**.
- **My Environments**, a built-in AO, media player, calculator, world clock and console games.
- KV visual effects, running on the GPU.
- Game controller support, WebRTC voice and a **WebView2** web engine with CEF as a fallback.
- **Re-request Appearance** on the avatar menu, for avatars that stay grey or undressed.

---

## 🛡️ KRLV — RLVa Support

KRLV is the RLVa (Restrained Love Viewer – Advanced) command implementation for Kirstens Viewer. It is written from
the public RLVa API specification, with thanks to Marine Kelley and Kitty Barnett. Full reference:
[`indra/krlv/README.md`](indra/krlv/README.md).

- **Off by default.** Nothing a scripted object sends has any effect until you turn KRLV on.
- **KRLV 1.3.0:** only your own objects, whitelisted objects and a nominated owner's objects are heard by default; a permission request that includes money (debit) is never accepted automatically; one `@` command syntax.
- **163 commands in 17 categories**, with a few documented scope limits.
- **KRLV Control**, redesigned for S24.8: opens only when your maturity preference is Adult, is PIN-locked (a deterrent on shared computers, not strong security) and re-locks automatically.
- Owner notices, a safeword that clears every restriction, object whitelist and blacklist, signed state files with tamper warnings (tamper-evident, not tamper-proof), and auto-reply.

---


## ⬆️ Upgrading from an Earlier Version

- **The old skins are gone.** Looks are now chosen as themes, in Preferences or Theme Studio.
- **GLTF support is on by default**, and regions no longer change it.
- The old Advanced Graphics window and the old environment editors have been removed.

- New starting settings apply to new installations and factory resets, and are listed in the in-viewer guide. Settings you have saved are not changed.
- The classic preferences, statistics bar, lag meter, scene monitor and performance windows have been replaced. **Automatic frame-rate adjustment has been removed.**
- A **newly chosen cache folder** gets its own `S24 Cache` subfolder. Folders you already use stay where they are.
- **Installer:** upgrading keeps your settings unless you tick otherwise, and uninstalling asks before removing settings and chat logs. Opening `secondlife://` links with Kirstens Viewer is optional and off by default. Uninstalling always removes the cache.
- **Login screen options** (Debug Settings): `LoginBackdrop`, `LoginMusic`, `LoginLiveInfo`.

## ⚠️ Known Issues

- Some meshes may experience occasional alpha issues.
- The light UI is a work in progress.
- **Shader compiling on graphics cards below the minimum specification:** such a card may take a very long time, or hang, while shaders are prepared. This is a limit of the hardware.
  - *Mitigation:* S24 ships with its shaders already compiled, so a normal start does not have to build them. Settings outside that shipped set are compiled once on your computer and then cached.
- **DXVK is experimental** (intended for Proton and Steam Deck users). It is off by default and needs a restart to switch. Window pop-out is unavailable while running on it.

---

## ⚖️ Legal & Compliance

> **Not affiliated with Linden Lab.** Users must adhere to the [Second Life Terms of Service](https://lindenlab.com/tos).

> *This software is provided "as is" with no warranty. You assume all risk of use and agree that the Kirstens Viewer team is not liable for any loss or disruption caused by use of this software.*

---


## 🔒 Privacy

- **No updater** is included: the viewer never checks for or downloads updates by itself.
- **No crash reporter** is included: crash dumps are never written or uploaded, and Windows Error Reporting is turned off. As in other Second Life viewers, signing in tells Second Life whether the previous session ended normally.

**What the viewer still sends.** Like other Second Life viewers, it sends the statistics report Second Life servers
ask for: at sign-in, every five minutes and at sign-out. It includes hardware, operating system and performance
details and machine identifiers (including a network adapter address and serial number), and the sign-out report also
lists settings you have changed. Linden Lab's periodic asset-metrics upload is removed, though a final summary is
still sent at sign-out. These reports cannot currently be switched off.

**The login screen.** While it is showing, the viewer loads Linden Lab's login page (with your viewer version,
language and operating system) and, by default, reads Linden Lab's public figures (residents in world, L$ rate,
sign-ups) and the Second Life grid status feed. The figure and status requests carry no account, avatar or computer
details, though as with any web request the server sees your IP address. To switch them off, set `LoginLiveInfo` to
false in Debug Settings.

---


## 🏗️ Release History

| Build | Codename | Version |
|-------|----------|---------|
| 2182  | OTHAN    | S24.1   |
| 2342  | DRIF     | S24.2   |
| 2527  | FARA     | S24.3   |
| 2700  | SJAANDI  | S24.4   |
| 3075  | VETR     | S24.5   |
| 3322  | LYSI     | S24.6   |
| 3500  | MAGN     | S24.7   |
| 5001  | HRADR    | S24.8  |
| **5374** | **ELDR** | **S24.9 Beta (current release)** |

**Forked from Second Life Viewer 26.5, with fixes up to 26.5.2 and Linden's December 2026 develop**

---

### 💬 Message from Kirstenlee

> *Thank you for your time and interest.*
> *Best wishes always,*
> *Kirstenlee Cinquetti*

---


<!-- CHECK BEFORE PUBLISHING: sign the release build, confirm with Get-AuthenticodeSignature, and correct these details if the certificate changed. -->
**Release binaries are signed:** Authenticode, verified and timestamped.

- Signer: Lee Quick (Open Source Developer), Certum Code Signing 2021 CA
- Certificate serial: `42A6B2AF506CF74D014E99C3C64B2E58`
- Thumbprint (SHA-1): `18DC6635B5F5637EFB33332795F4F652C8047037`
- Valid until: 18 July 2027


---

## 📬 Footer

Kirstens Viewer is independently developed and open source: code from the Linden Lab viewer is under the GNU LGPL 2.1, and original S24 files are under the MIT licence. For support and build reports, use the [SourceForge project page](https://sourceforge.net/projects/kirstensviewers/).  
Special thanks to SourceForge for hosting this project and supporting the open source community.

> *"I learned very early the difference between knowing the name of something and knowing something."* — Richard P. Feynman
