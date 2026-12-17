# CrossPoint Bookshelf for the EEGO Reader A4

A custom build of [CrossPoint](https://github.com/crosspoint-reader/crosspoint-reader) for the EEGO Reader A4 with a home screen that looks like a real bookshelf. The look is inspired by AndyHazz's [Bookshelf plugin for KOReader](https://github.com/AndyHazz/bookshelf.koplugin), and all credit for the original design goes to AndyHazz.

![Overview](0%20Overview.png)

## What's in it

- **Bookshelf home:** your folders become shelves, with books shown as spines. Favourites and the book you're reading sit face-out with their covers. Opened a book by accident? It stays a spine unless you actually turn a page.
- **Tap to preview:** tap a spine to show that book on the Now Reading card, then tap it again to open it. Tap the book you're reading to switch back.
- **Now Reading card:** cover, description, progress and time left in the book.
- **Recent and Collections tabs:** your latest books, and your folders as stacks. Open a collection to see a series in order, with its book numbers.
- **Long-press a book** to open it, favourite it, mark it as finished, mark it as unopened or see its info.
- **Reading calendar:** time read each day, days read and your streak, with a day view.
- **Reader extras:** time at the top of every page, a footer you cycle by tapping the bottom middle, tap the bottom-left corner to turn the light on or off, tap the top-right corner to bookmark (with a dog-ear), pinch to change text size, warmer light in the evening, and a 12-hour clock option without AM/PM (**Settings → System → Clock → Clock Format**).
- **End-of-book menu:** next in series, mark as read, favourite, back home.
- **Re-read tracking**, adds a tag whenever you re-read a book!
- **Shelf Greys setting:** fast updates with no flashing by default, or true greys if you don't mind the refresh.

## Install

### Already running CrossPoint?

If your A4 already has CrossPoint on it and **Settings → System** has **SD Card Firmware Update**, you don't need a computer:

1. Download `crosspoint-bookshelf-eego_a4.bin` from Releases.
2. Copy it to the top level of your SD card, or upload it with **File Transfer**.
3. Go to **Settings → System → SD Card Firmware Update** and pick the file.
4. When it restarts, go to **Settings → Display → UI Theme** and choose **Bookshelf**.

Your books and settings stay as they are. You can delete the `.bin` from the card afterwards.

If you can't find **SD Card Firmware Update**, or it says the file is for a different device or is too large, use the full install below instead.

### Full install (from the original firmware)

This is a fan-made build and A4 support in CrossPoint is still new, so **back up your reader first**.

You'll need Python 3 and a USB-C cable that carries data. Plug in the A4 and keep it awake while you run each step. Download both `.bin` files from Releases and put them in your Downloads folder.

#### Mac

Open Terminal and run these one at a time.

1. Set up esptool, the flashing tool:
   ```
   python3 -m venv ~/esptool-env
   ~/esptool-env/bin/pip install esptool
   ```
2. Back up the original firmware (takes a few minutes):
   ```
   ~/esptool-env/bin/esptool --chip esp32s3 read-flash 0 ALL ~/Desktop/eego-a4-backup.bin
   ```
3. Install:
   ```
   ~/esptool-env/bin/esptool --chip esp32s3 write-flash 0x0 ~/Downloads/crosspoint-bookshelf-eego_a4-FULL-first-install.bin
   ```

#### Windows

Install Python from python.org first if you don't have it. Then open **Command Prompt** and run these one at a time.

1. Set up esptool:
   ```
   py -m venv %USERPROFILE%\esptool-env
   %USERPROFILE%\esptool-env\Scripts\pip install esptool
   ```
2. Back up the original firmware:
   ```
   %USERPROFILE%\esptool-env\Scripts\esptool --chip esp32s3 read-flash 0 ALL %USERPROFILE%\Desktop\eego-a4-backup.bin
   ```
3. Install:
   ```
   %USERPROFILE%\esptool-env\Scripts\esptool --chip esp32s3 write-flash 0x0 %USERPROFILE%\Downloads\crosspoint-bookshelf-eego_a4-FULL-first-install.bin
   ```

If esptool can't find the reader, open Device Manager and check it shows up under **Ports (COM & LPT)**. If it doesn't, try another cable or USB port.

#### Linux

Open a terminal and run these one at a time.

1. Allow your user to talk to the reader, then log out and back in:
   ```
   sudo usermod -aG dialout $USER
   ```
   (On Arch and Fedora the group may be `uucp` instead of `dialout`.)
2. Set up esptool. On Debian or Ubuntu, run `sudo apt install python3-venv` first.
   ```
   python3 -m venv ~/esptool-env
   ~/esptool-env/bin/pip install esptool
   ```
3. Back up the original firmware:
   ```
   ~/esptool-env/bin/esptool --chip esp32s3 read-flash 0 ALL ~/eego-a4-backup.bin
   ```
4. Install:
   ```
   ~/esptool-env/bin/esptool --chip esp32s3 write-flash 0x0 ~/Downloads/crosspoint-bookshelf-eego_a4-FULL-first-install.bin
   ```

#### No-install option (any computer)

In Chrome or Edge, go to espressif.github.io/esptool-js, click **Connect**, pick the reader, set the address to `0x0`, choose `crosspoint-bookshelf-eego_a4-FULL-first-install.bin` and click **Program**. This can't make a backup, so do the backup step above first if you can.

### After installing

Unplug the A4, hold Power for about 10 seconds, then turn it on.

**Turn on the bookshelf:** if your home screen doesn't look like a bookshelf yet, go to **Settings → Display → UI Theme** and choose **Bookshelf**. This can happen if your reader kept its old settings from the original firmware.

**Updates:** copy `crosspoint-bookshelf-eego_a4.bin` to the SD card (or upload it with File Transfer) and use **Settings → System → SD Card Firmware Update**. No computer needed. If an older `.bin` with the same name is already on the card, delete it first. Once the update is installed you can delete the `.bin`.

**Going back:** flash your `eego-a4-backup.bin` at `0x0` the same way you installed.

**Tip:** put your books in folders inside `/books` on the SD card. Each folder becomes a shelf.

## Credits

- [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader), MIT licence. This build keeps CrossPoint's licence and copyright notice.
- Design inspired by AndyHazz's [Bookshelf plugin for KOReader](https://github.com/AndyHazz/bookshelf.koplugin). The shelves, spines and Now Reading card all come from AndyHazz, so go give the plugin a star.
- This build is a separate C++ rewrite for CrossPoint and doesn't include any of the plugin's code or images (the plugin itself is AGPL-3.0).
- EB Garamond font, SIL Open Font Licence.

Only tested on the EEGO Reader A4. Use at your own risk.
