# Laser Finger preview

An unofficial preview of Laser Finger, a window effect by Evan Hawman. When you click a window that is partly covered, a
laser from your cursor cuts the window in front, and the piece falls away. It also plays when a window opens, closes,
minimizes, or comes back. When you drag a window, it lifts off the screen and drops sparks, then slams down where you
let go. A window that you maximize slams down too.

![Laser Finger](https://raw.githubusercontent.com/ehawman/PlasmaZones/issue-media/focus-packs/laser-finger.webp)

Laser Finger needs features that PlasmaZones does not have yet. So this folder builds PlasmaZones 3.7.0 with those
features added. It is not from the PlasmaZones team, so please do not send them bug reports about it. Tell Evan instead.

## Before you start

- You need Arch Linux or EndeavourOS, KDE Plasma 6.7 or 6.8 on Wayland, and an Intel or AMD 64-bit processor.
- It replaces PlasmaZones if you already have it. Your settings stay.
- Part of it runs inside KWin, which draws your whole desktop. If it crashes, your desktop can go with it, so save your
  work first. So far it has only been used on one PC.
- On a 4K screen, the effect can stutter on a slower graphics card.
- Bright light and sparks move quickly across the screen. Skip it if flashing lights are a problem for you.

## Install

1. Update your system and restart, so that the build matches the KWin that you run:

   ```
   sudo pacman -Syu --needed base-devel git
   ```

2. Get this folder and build it. The build can take from a few minutes to half an hour or more, and uses a few gigabytes
   of disk space:

   ```
   git clone --depth 1 -b laser-finger-preview https://github.com/ehawman/PlasmaZones.git laser-finger-preview
   cd laser-finger-preview
   makepkg -si
   ```

   It asks for your password to install what it needs, and again at the end to install the package. If it says that
   `plasmazones-bin` or `plasmazones-git` is in conflict, answer yes to replace it.

3. Start PlasmaZones with your session:

   ```
   systemctl --user enable --now plasmazones.service
   ```

4. Log out and back in.

## Turn it on

1. Open **PlasmaZones Settings**, and switch the sidebar to **Advanced**.
2. Under **Animations**, open the **Windows** page.
3. On the **All Windows** card, set the shader pack to **Laser Finger** and the duration to about **1200 ms**.
4. On the **Focused** card, set **Focused animation** to **On the part that was covered**.
5. Under **Animations**, in **Motion**, open the **Window Motion** page, and set the shader pack on the **All Windows**
   card to **Laser Finger**. This is for maximize, restore, and zones.
6. In **Motion**, open the **Window Dragging** page, and set the shader pack on the **Dragged** card to **Laser Finger**.
   Dragging has a setting of its own.
7. Save.

To try it, put one window partly over another, then click the one behind. Then minimize it and bring it back. Then drag
it by its title bar and let go.

## Undo it

To only turn the effect off, remove the shader pack from the two **All Windows** cards and the **Dragged** card.

To go back to the normal PlasmaZones, install it from the AUR, then log out and back in:

```
yay -S --rebuild plasmazones
```

To remove PlasmaZones completely:

```
systemctl --user disable --now plasmazones.service
sudo pacman -Rns plasmazones
```

If the desktop does not start, press Ctrl+Alt+F3, log in, run the `pacman` command above, and restart.

## If it stops working

A KWin update can turn the effect off until you build it again. Run `git pull`, then `makepkg -sif` in this folder. A
newer PlasmaZones from the AUR replaces this preview, and Laser Finger then stops working as it should.

## What is in here

- `laser-finger-preview.patch`: the changes to PlasmaZones 3.7.0, all in its KWin effect.
- `laser-finger/`: the effect.
- The other files are the AUR recipe of PlasmaZones 3.7.0, with small changes to `PKGBUILD`.

The patch is under GPL-3.0-or-later, as PlasmaZones is. The effect is under LGPL-2.1-or-later.
