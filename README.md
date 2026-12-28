# Icon Organizer

A small Windows app that sorts your desktop icons into labelled boxes and keeps them away from the part of the wallpaper you want to see.

![Icon Organizer showing 31 icons sorted into boxes on the left side of a wallpaper](docs/screenshot.png)

## What it does

- Sorts icons into groups: Files, Browsers, Work, Coding, Video & Audio, Games & Fun, Tools and Other.
- Shows a preview before anything changes.
- Places the boxes on the left, right, top or bottom, or inside a frame you draw.
- Draws the boxes on a copy of your wallpaper. You can turn this off.
- Keeps icons in place. If Windows scrambles them, the app puts them back, also after a restart.
- Lets you drag an icon to another box on the desktop itself. It joins that group.
- Sorts new icons into the right box by itself.
- Restores your old icon positions and wallpaper with one button.

It does not move, rename or delete your files. It changes only icon positions, the wallpaper, and the desktop's "Auto arrange icons" and "Align icons to grid" settings. The restore button puts all of these back.

## How to use it

1. Build `IconOrganizer.exe` (see below) and open it. There is nothing to install.
2. Check the preview. Drag an icon to another box if it is in the wrong group.
3. Click **Organize my desktop**.
4. Press **Win + D** to see your desktop.
5. Close the window. The app keeps running near the clock and starts with Windows. Right-click its icon there to exit, or to turn off "Start with Windows".

Right-click an icon to make a new group. Double-click a box title to rename it.

Windows may show "Windows protected your PC", because the app is not signed.

## Build it

On Linux:

```sh
sudo apt install g++-mingw-w64-x86-64-posix
./build.sh
```

On Windows, install [MSYS2](https://www.msys2.org), then run this in the "MinGW x64" terminal:

```sh
pacman -S mingw-w64-x86_64-gcc
./build.sh
```

## Change how icons are sorted

Open `rules.h`, add a word to a group, and build again. The longest matching word wins, so "nvidia broadcast" beats "nvidia".

## Files

| File | What it does |
|---|---|
| `main.cpp` | The window, buttons, drag and drop |
| `desktop.h` | Reads and moves the icons, reads and sets the wallpaper |
| `layout.h` | Fits the boxes into the space |
| `rules.h` | Decides the group for each icon |
| `render.h` | Draws the boxes |
| `store.h` | Saves your groups and the undo copy |
| `tests/` | Layout test, and a pretend desktop for testing |

To run the layout test: `g++ -std=c++17 tests/test_layout.cpp -o test_layout && ./test_layout`

Your groups, the undo copy and a short log are saved in `%LOCALAPPDATA%\IconOrganizer`.

## Limits

- When you drag an icon on the desktop, Windows can move all icons for a moment before the app puts them back.
- The app is new and has been tested on one real Windows PC and a simulated desktop. If icons end up in the wrong place, `log.txt` shows what happened.
- With more than one screen, all icons go to the main screen.
- Boxes are not available with a wallpaper slideshow or Windows Spotlight. Icons are still sorted.
