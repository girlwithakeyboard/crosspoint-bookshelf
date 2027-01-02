# CrossPoint Bookshelf for the EEGO Reader A4

A custom build of [CrossPoint](https://github.com/crosspoint-reader/crosspoint-reader) for the EEGO Reader A4 with a home screen that looks like a real bookshelf. The look is inspired by AndyHazz's [Bookshelf plugin for KOReader](https://github.com/AndyHazz/bookshelf.koplugin), and all credit for the original design goes to AndyHazz.

### Xteink X4 Pro and BOOX Picco (beta)

**[Download the latest version](https://github.com/girlwithakeyboard/crosspoint-bookshelf/releases/latest)** and use the files ending in **x4pro** or **picco**. They're only for those readers. The BOOX Picco installs differently, see [BOOX Picco](#boox-picco) below.

### Xteink X3, Xteink X4 and Metalio E-Ink 4 (test version)

**[Download the beta](https://github.com/girlwithakeyboard/crosspoint-bookshelf/releases/tag/v1.8-beta)** and use the file ending in **x3-x4** for the Xteink X3 and X4, or **metalio_eink4** for the Metalio E-Ink 4 (the regular one, not the Plus). These have only been tested on a simulator so far, so please only try them if you're okay with reinstalling CrossPoint if something goes wrong. See [X3, X4 and Metalio E-Ink 4](#x3-x4-and-metalio-e-ink-4) below.

Based on **CrossPoint 2.1.0**. When CrossPoint releases an update, it's brought into a new Bookshelf version, so you get both through the normal update check.

![Overview](0%20Overview.png)

## What's in it

- **Bookshelf home:** your folders become shelves, with your books as spines and your favourites face-out.
- **Now Reading card:** cover, description, progress and time left.
- **Collections:** make your own, or let your series group themselves.
- **Your own tabs:** rename them, move them and choose what they show.
- **Reading calendar:** what you read each day, and your streak.
- **Fonts per book:** give one book its own font, size and spacing.
- **Reader extras:** ruled lines, bold text levels, tap zones, custom footers and more.

Some features are [different on the X3 and X4](#x3-x4-and-metalio-e-ink-4).

<details>
<summary><b>See everything</b></summary>

#### Home and shelves

- **Bookshelf home:** your folders become shelves (folder tabs include their sub-folders), with books shown as spines. Favourites and the book you're reading sit face-out with their covers. Opened a book by accident? It stays a spine unless you actually turn a page.
- **Tap to preview:** tap a spine to show that book on the Now Reading card, then tap it again to open it. Tap the book you're reading to switch back.
- **Now Reading card:** cover, description, progress and time left in the book.
- **Long-press a book** to open it, favourite it, mark it as finished, mark it as unopened, add it to a collection or see its info. Finished books also get **Read again**.
- **Rename shelves:** tap a shelf's name tag, or hold a collection, to give it a new name. Your folders on the SD card stay as they are. You can also add a folder as its own tab from there.
- **Home screen clock:** at the top of the screen, next to the battery, in the Now Reading card, or off (**Settings → Display → Home Screen Clock**). It's at the top of the screen by default. Set it to **Off** if you prefer the old look.
- **Home screen text:** choose Garamond, Sans or **My UI Font**, which uses any font on your card (pick it in **Settings → Display → UI Font**). Set the size to Small, Standard or Large, and hide the book description if you like (**Settings → Display**).
- **Jump A to Z:** tap the page number at the bottom to jump straight to a letter. Great for big libraries.
- **Finished ticks:** finished books get a tick on their spine, and face-out books get a round tick badge that matches the favourite heart.
- **Browse Files** from the ☰ menu, to find any file on your card.

#### Tabs and collections

- **Recent and Collections tabs:** your latest books, and your collections as stacks. Open a collection to see a series in order, with its book numbers.
- **Make your own collections:** hold any book and choose **Add to collection**. A book can be in more than one, and no files are moved. Hold a collection to rename it, delete it or add it as a tab. To add lots at once, hold a book, choose **Select several**, tick the books you want and tap **Add to**.
- **Series as collections:** every series with two or more books gets its own stack, from the book's own series details, so books all in one folder can still be grouped (**Settings → Display → Series as Collections**).
- **Make the tabs yours:** hold any tab to edit it, like in AndyHazz's plugin. Rename it, choose what it shows (all books, recent, collections, favourites, reading, finished, unread or one folder), pick spines, covers or a list, change the sort (folder, series, title, author, last read or recently added), move it left or right, hide it, or add new tabs (up to five show at once).

#### Reading

- **Text settings in the reader:** tap the middle of the page, then **T**, to change font, font size, line spacing, alignment, margins and Bold Text without leaving the book. The page changes as you pick.
- **Fonts per book:** give one book its own font, size, line spacing, margins and bold. Tap **T** and turn on **Just this book**, and your other books stay the same.
- **Fonts with missing characters:** if your font doesn't have a character, like "…", Bookshelf borrows it from the built-in font instead of showing a box.
- **Emojis as text:** emojis your font doesn't have show as typed ones, like :) ;) and <3.
- **Bold Text levels, Kindle style:** Off, then 1 to 5. Levels 1 and 2 darken the letter edges like contrast in KOReader, 3 and 4 switch to the bold font, and 5 is the heaviest. Also in **Settings → Reader**.
- **Ruled lines:** dotted or solid lines under your text, like a notebook (Text panel, or **Settings → Reader**).
- **Footer:** tap the bottom middle of a page to switch between your status bar, time left, page and chapter, or nothing. Prefer just your own status bar? Turn off **Tap Bottom to Change Footer** (**Settings → Reader**).
- **Tap zones:** choose what tapping each part of the page does, like turning the page, opening text settings or closing the book (**Settings → Controls → Taps and gestures → Tap Zones**).
- **Light swipes:** slide up or down along the left edge of the page for brightness, or the right edge for warmth, while the light is on. Turn it on in **Settings → Controls → Taps and gestures → Edge Swipes for Light**.
- **Clock on Page:** turn off the clock at the top of reading pages for a full page of text (Text panel, or **Settings → Reader**).
- **Reader extras:** time at the top of every page, a footer you cycle by tapping the bottom middle, tap the bottom-left corner to turn the light on or off, tap the top-right corner to bookmark (with a dog-ear), pinch to change text size, warmer light in the evening, and a 12-hour clock option without AM/PM (**Settings → System → Clock → Clock Format**).

#### Calendar and finished books

- **Reading calendar:** time read each day, days read and your streak, with a day view. Days with more than one book show them stacked.
- **End-of-book menu:** next in series, mark as read, favourite, back to the book, read again or back home.
- **Re-read tracking**, adds a tag whenever you re-read a book!

#### Settings and sleep screen

- **Shuffle sleep screen:** picks your custom images or the transparent overlay at random each time (**Settings → Display → Sleep Screen**).
- **Shelf Greys setting:** fast updates with no flashing by default, or true greys if you don't mind the refresh.
- **Button navigation (X3 and X4):** move around the shelves with the buttons, with little sideways books as the button labels. Prefer the original labels, or none? Change them in **Settings → Display → Button Labels**.

</details>

## Updates over Wi-Fi

From v1.3, the reader checks for a new CrossPoint Bookshelf release the first time it connects to Wi-Fi after starting up. If there is one, it tells you, and an **Update** button shows at the bottom left of the home screen. Tap it, or go to **Settings → System → Check for Updates**, to install it over Wi-Fi. Your books and settings stay as they are.

This works on the EEGO A4 and Xteink X4 Pro. The BOOX Picco can't update over Wi-Fi or from the SD card, so it updates over USB (see below).

## Install

It's two easy steps: put CrossPoint on your reader with the official installer, then add the bookshelf from your SD card. No Terminal needed.

### 1. Install CrossPoint

Go to [crosspointreader.com](https://crosspointreader.com), click **Install CrossPoint**, choose the **EEGO Reader A4** and follow the steps. You'll need Chrome or Edge on a computer and a USB-C cable that carries data.

Already running CrossPoint? Skip to step 2.

### 2. Add the bookshelf

1. Download `crosspoint-bookshelf-eego_a4.bin` from Releases.
2. Copy it to the top level of your SD card, or upload it with **File Transfer**.
3. Go to **Settings → System → SD Card Firmware Update** and pick the file.
4. When it restarts, go to **Settings → Display → UI Theme** and choose **Bookshelf**.

Your books and settings stay as they are. You can delete the `.bin` from the card afterwards.

If it says the file is for a different device or is too large, use the advanced install below instead.

<details>
<summary><b>Advanced: install with a computer (and back up the original firmware)</b></summary>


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


When it's done, unplug the A4, hold Power for about 10 seconds, then turn it on.

</details>

### BOOX Picco

The BOOX Picco has no SD Card Firmware Update or Wi-Fi updates in CrossPoint, so Bookshelf goes on over USB, the same way CrossPoint does. Use `crosspoint-bookshelf-picco.bin` and **never the FULL file**: on the BOOX Picco that would replace BOOX's own startup and recovery files.

1. Download `crosspoint-bookshelf-picco.bin` from Releases (not a FULL file).
2. On your computer, open [crosspointreader.com/install](https://crosspointreader.com/install) in Chrome or Edge and plug in your BOOX Picco with a USB cable that supports data.
3. Choose **BOOX**, then **BOOX Picco**.
4. Under **Advanced options**, choose **Custom .bin** and pick the file you downloaded.
5. Click **Flash** and follow the steps on the page. Keep the cable connected until it finishes.
6. Once it restarts, go to Settings → Display → UI Theme and choose **Bookshelf**.

Use the same steps for each new version. If the BOOX Picco isn't running CrossPoint yet, the page explains how to put it in flash mode first.

Prefer the command line? With esptool set up as in the advanced steps above, run:
```
esptool --chip esp32s3 write-flash 0xE0000 crosspoint-bookshelf-picco.bin
```
This writes only the app, so BOOX's startup and recovery files stay untouched.

### X3, X4 and Metalio E-Ink 4

1. Install CrossPoint from [crosspointreader.com](https://crosspointreader.com) if you don't have it yet.
2. Download the `.bin` for your reader from the [beta](https://github.com/girlwithakeyboard/crosspoint-bookshelf/releases/tag/v1.8-beta) and copy it to your SD card.
3. Go to **Settings → System → SD Card Firmware Update** and pick the file.
4. When it restarts, go to **Settings → Display → UI Theme** and choose **Bookshelf** if your home screen doesn't look like one yet.

**Using the buttons (X3 and X4):** Left and Right move along the books, the side buttons move up and down, and Select opens. Hold Select on a book for its menu. Back closes things, or opens the book you're reading.

**What's different on the X3 and X4:**
- Home shows up to 60 books to save memory, with your recent reads and favourites first. The rest are still in your Library.
- Books aren't grouped by series yet, and there's no Shelf Greys setting.
- Anything that needs a touchscreen or a light, like tap zones and light swipes, isn't on these.
- The X4 doesn't have a built-in clock, so it doesn't have the reading calendar or the clock.

Tried it? Please tell me how it went in [Discussions](https://github.com/girlwithakeyboard/crosspoint-bookshelf/discussions)!

### After installing

**Turn on the bookshelf:** if your home screen doesn't look like a bookshelf yet, go to **Settings → Display → UI Theme** and choose **Bookshelf**. This can happen if your reader kept its old settings from the original firmware.

**Updates:** on the EEGO A4 and X4 Pro, from v1.3 the reader tells you about new releases over Wi-Fi (see **Updates over Wi-Fi** above). You can also copy `crosspoint-bookshelf-eego_a4.bin` to the SD card (or upload it with File Transfer) and use **Settings → System → SD Card Firmware Update**. No computer needed. If an older `.bin` with the same name is already on the card, delete it first. Once the update is installed you can delete the `.bin`.

**Going back:** to go back to plain CrossPoint, install it again from [crosspointreader.com](https://crosspointreader.com). To go back to the original EEGO firmware, flash your `eego-a4-backup.bin` at `0x0` using the advanced steps.

**Tip:** put your books in folders inside `/books` on the SD card. Each folder becomes a shelf.

## Questions, ideas and bugs

Need help installing, or have an idea? Head to [Discussions](https://github.com/girlwithakeyboard/crosspoint-bookshelf/discussions). Found a bug? Open an [Issue](https://github.com/girlwithakeyboard/crosspoint-bookshelf/issues) and include your version from **Settings → System → About**.

## Building from source

Bookshelf builds with [PlatformIO](https://platformio.org), the same way as CrossPoint. It's based on CrossPoint 2.1.0.

```
git clone --recursive https://github.com/girlwithakeyboard/crosspoint-bookshelf
cd crosspoint-bookshelf
pio run -e eego_a4-gh_release   # EEGO Reader A4
pio run -e x4pro-gh_release     # Xteink X4 Pro
pio run -e picco-gh_release     # BOOX Picco
pio run -e gh_release           # Xteink X3 and X4
pio run -e metalio_eink4-gh_release   # Metalio E-Ink 4
```

The firmware ends up in `.pio/build/<environment>/firmware.bin`. Most of Bookshelf lives in `src/components/BookshelfHomeUi.cpp` (the home screen), with smaller changes to the reader and settings. CrossPoint's original README is in [docs/CROSSPOINT_README.md](docs/CROSSPOINT_README.md).

## Support Bookshelf

Bookshelf is free and always will be. If you'd like to say thanks, you can [buy me a coffee on Ko-fi](https://ko-fi.com/girlwithakeyboard) 🩷

## Credits

- [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader), MIT licence. This build keeps CrossPoint's licence and copyright notice.
- Design inspired by AndyHazz's [Bookshelf plugin for KOReader](https://github.com/AndyHazz/bookshelf.koplugin). The shelves, spines and Now Reading card all come from AndyHazz, so go give the plugin a star.
- This build is a separate C++ rewrite for CrossPoint and doesn't include any of the plugin's code or images (the plugin itself is AGPL-3.0).
- EB Garamond font, SIL Open Font Licence.

I only own the EEGO Reader A4, so that's the only one I've tested myself. Use at your own risk.
