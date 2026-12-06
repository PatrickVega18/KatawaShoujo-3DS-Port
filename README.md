<p align="center">
  <img src="logo.png" width="400" alt="Katawa Shoujo 3DS">
</p>

# Katawa Shoujo - 3DS Port

> An unofficial port of the visual novel **Katawa Shoujo** for Nintendo 3DS.

The project started around November 2024, after I played the game again after many years. I wanted to bring it to one of my favorite consoles... the 3DS.

The earlier version used Unity. This version is a **native C port**. It is still, more than anything, a personal project, so here we are n.n

This would not be possible without the work of **Four Leaf Studios**. Visit the [official Katawa Shoujo website](https://katawa-shoujo.com/) to download the original game and learn more about its creators.

## 📊 Project Status

The current native version is **Demo v1.0.0**, with **Spanish and English** support.

The demo includes the prologue, the complete Act 1 and a short introduction to each of the five character routes: Emi, Hanako, Lilly, Rin and Shizune. Videos follow your selected language.

## 🎮 Features and Controls

The native version includes stereoscopic presentation, 99 save slots with thumbnails, dialogue history, audio and text-speed settings, and an Extras menu with music, gallery and cinema sections.

| Control | Action |
| --- | --- |
| D-pad / Circle Pad | Navigate menus and choices. |
| A | Confirm choices, reveal text or advance dialogue. |
| B / START | Open the in-game menu or go back where supported. |
| Touchscreen | Use menu buttons, the dialogue area and settings sliders. |
| X in the save list | Open the delete confirmation. |
| 3D slider | Adjust stereoscopic depth. |

Animations and audio keep playing while the in-game menu is open.

## 💾 Installation

**If you have Demo v0.2 installed, uninstall it before installing this version.**

You need a console with custom firmware and **FBI** installed. Choose the `.cia` file for your console:

| Console | Installer |
| --- | --- |
| Nintendo 3DS, 3DS XL or 2DS | `KatawaShoujo3DS_OLD.cia` |
| New Nintendo 3DS, New 3DS XL or New 2DS XL | `KatawaShoujo3DS_OLD_NEW.cia` |

1. Copy the chosen `.cia` to your console's SD card.
2. Open **FBI** and locate the file.
3. Select **Install and delete CIA**.
4. Return to the HOME Menu and open the game.

Both native versions share your saves. Installing one version replaces the other.

## ⚠️ Warning

- **Unofficial Port:** This is a non-profit, fan-made project. It is not affiliated with, authorized, or endorsed by Four Leaf Studios or any other group or company.
- **Original Content:** Katawa Shoujo contains themes of disability and deals with some mature subject matter, including sexuality and adult situations. Player discretion is advised.

## 👥 Credits

- **Four Leaf Studios:** Creators of the story, characters, art and music of Katawa Shoujo. All credit for the original work belongs to them.
- **Patrick Vega / Cratobeta:** Nintendo 3DS port. Programmer... and all that stuff XD
- **u/AWONAO**: Tester. Thanks for testing the demo and sharing feedback!
- [**Katawa Shoujo: Re-Engineered**](https://fhs.sh/projects/ksre): For allowing me to use assets such as images and effects.
- [**The katawashoujo subreddit**](https://www.reddit.com/r/katawashoujo): For being the space where I could share this project n.n

The third-party Moflex demux and audio sources retain their **LGPL-2.1** license and notices. See [`vendor/moflex/README.md`](vendor/moflex/README.md) and [`vendor/moflex/LICENSE`](vendor/moflex/LICENSE).

## 🐞 Feedback

If you find a bug, please send me a DM on Reddit **u/Cratobeta_18** or post in [**r/KatawaShoujo3DSPort**](https://www.reddit.com/r/KatawaShoujo3DSPort) so I can take note of it n.n

<details>
<summary>💻 For developers</summary>

This repository shares selected parts of the native game code. Some implementation modules, game resources and preparation tools are not included, so the current source tree is not a standalone build package. Video playback uses an external Fast decoder from Unity N3DS, which is not included here.

Earlier Unity versions remain in the repository history and existing releases.

</details>

Thanks for playing!
