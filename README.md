# yt-arch

One window for a home **Jellyfin** library: download YouTube channels, name your other downloads the way Jellyfin
reads them, send them to the server, and look after the server and its network. Free and open source (GPL-3.0),
one file to run on Windows.

> [!NOTE]
> **Work in progress.** There's no release to download yet, and *yt-arch* is a working name. The YouTube part works
> and has been tested with real downloads; the rest is built and tested on test data, but not yet against a real
> Jellyfin server. [Status](#status) says exactly what works.

![The YouTube page: three channels on the left, the chosen channel's videos on the right with their type, upload dates, lengths, sizes and states, and the channel's own options below the list of channels](.github/screenshot.png)

## A quick look

![A card is dragged by its title: it stays faintly at its old place, a see-through copy follows the pointer, the card below slides up, and the card is dropped in its new place, then dragged back to the top](.github/readme/card-drag.gif)

**Arrange the window your way:** drag a card to another place or the other column, fold it, or lock it in place.

<table>
<tr>
<td width="50%" valign="top">
<img src=".github/readme/download.png" alt="Two videos downloading at once: their progress in the list, the speed, the time left and the total in the Download Progress card"><br>
<b>Downloads whole channels.</b> Several videos at once, with the speed, the time left and retries.
</td>
<td width="50%" valign="top">
<img src=".github/readme/hover.png" alt="The pointer on a video in the list: its thumbnail, title, date, kind and size beside the list"><br>
<b>Point at a video to see it.</b> Its thumbnail, date and size, without opening YouTube.
</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src=".github/readme/staging.png" alt="The Staging page: downloaded release files, the movie or episode each one was matched to, and the new Jellyfin name"><br>
<b>Names your downloads for Jellyfin.</b> Release names become <code>Movie (Year)</code> and <code>Show S01E02</code>, with IMDb IDs.
</td>
<td width="50%" valign="top">
<img src=".github/readme/transfer.png" alt="The Transfer page: five named files ready to send to the media server with rsync"><br>
<b>Sends them to the server.</b> rsync (through WSL) or SFTP, with a preview first.
</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src=".github/readme/torrents.png" alt="The Torrents page with the built-in engine chosen, and the Search card listing results from several torrent sites with their size, seeds and leechers"><br>
<b>Torrents, two ways, and search.</b> qBittorrent through its Web UI or the built-in engine, with or without a VPN; torrent sites searched with qBittorrent's plugins.
</td>
<td width="50%" valign="top">
<img src=".github/readme/server.png" alt="The Server page connected: the status card, and the file manager with a clickable path, Places, the folder's list and a preview of the chosen folder"><br>
<b>A file manager on the server.</b> Places, a clickable path, Back and Forward, Trash and Undo, previews, Properties; plus its disk space, Jellyfin's state and an SSH console.
</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src=".github/readme/settings-library.png" alt="The Settings window's Library page: the library folder, the naming for new channels with an example, and what to save for Jellyfin"><br>
<b>Video Title or TV Episodes.</b> Each channel chooses how its videos are named.
</td>
<td width="50%" valign="top">
<img src=".github/readme/settings-shortcuts.png" alt="The Keyboard Shortcuts page of the Settings window: every command, grouped like the menus, with its keys"><br>
<b>Every shortcut can be changed</b>, here or with a right-click on the command in its menu.
</td>
</tr>
</table>

## What it does

- **YouTube:** paste a channel's link, choose what it includes (videos, Shorts, live streams) and tick the videos
  you want, choose the quality, format, subtitles and naming, and download. Checks for new videos by itself, and can keep only the newest ones.
- **Staging:** reads the folder your torrents download into, recognizes movies and episodes from their release
  names (with IMDb's own title list, kept on your PC), and makes Jellyfin-named copies in a Ready folder: hard links
  on the same drive, so they take no extra space and the originals keep seeding.
- **Transfer:** sends the Ready folder to the server, with rsync through WSL or over SFTP.
- **Server and Console:** saved SSH servers (key sign-in set up with one click), their status (disk space,
  uptime, whether Jellyfin runs), a full file manager on the server, and terminal tabs.
- **Torrents:** the torrents in qBittorrent (through its Web UI), or downloaded by the app's own engine, and a search
  of torrent sites with qBittorrent's search plugins.
- **Network:** ExpressVPN, Tailscale, DuckDNS and Nginx Proxy Manager in one place.
- **The window:** 44 color themes, cards that fold, move and lock, resizable panels and columns, and keyboard
  shortcuts you can change.

## Status

| Part | State | What has been tried |
|---|---|---|
| **YouTube** | ✅ Works | Real downloads of real channels: listing, quality, MKV, subtitles, thumbnails, `.nfo` files, both namings, titles with characters Windows doesn't allow. |
| **Staging** | ✅ Works | Release names from a real download folder are recognized; IMDb's whole title list (about 590,000 titles) downloads and is ready in under 20 seconds, and gives movies and episodes their IMDb IDs. |
| **Transfer** | 🟡 Built, partly tried | rsync through WSL was run for real into a local folder; SFTP against a public test server. Not yet sent to a real Jellyfin server. |
| **Server and Console** | 🟡 Works, being tried | Key sign-in set up on a real home server; its folders, search, Properties and Trash read there. Changing files (copy, move, Trash, archives, uploads) tested on a test server on this PC, not yet on the real one. |
| **Torrents: qBittorrent** | 🟡 Built, tested against a stand-in | Needs qBittorrent's Web UI switched on; not yet tried with a real qBittorrent. |
| **Torrent search** | ✅ Works | qBittorrent's search plugins, run here with Python: a real search found results in under a second. Through qBittorrent's own search: tested against a stand-in. |
| **Torrents: built-in engine** | ✅ Works (without the VPN) | A real torrent from the internet (an open film, 123 MB) downloaded in 43 seconds; two engines on one PC, a restart, pause and resume. The VPN-only mode not yet tried with the VPN on. |
| **Network** | 🟠 Started | ExpressVPN's status is read for real; connecting, Tailscale, DuckDNS and Nginx Proxy Manager are untested. |
| **Jellyfin library refresh** | 🟠 Untested | Asks Jellyfin to scan after downloads (needs an API key); not yet tried with a real server. |
| **Linux** | ⬜ Not yet | The code is meant to build on Linux, but it hasn't been built there yet. |
| **Releases** | ⬜ Not yet | No automatic builds or releases on GitHub yet. |

---

## How to use it

### First start

At the first start the app asks where to keep its data (settings, the list of channels, the download tools); the
suggested folder is fine. It then fetches the tools it needs into that folder: **yt-dlp** (kept up to date by
itself), **ffmpeg** and **Deno**. An ffmpeg already on your PC is used instead of a second copy.

### YouTube

1. Paste a channel's link (`https://www.youtube.com/@name`, or any page of the channel) into **Add Channel** and
   press **Add**. Its videos, Shorts and live streams are listed.
2. In **Channel Settings**, choose where it goes (**Save To**, your Jellyfin library folder), the **Quality**,
   **Format** (MKV or MP4), **Naming**, **Subtitles** and **Sponsor Segments** (kept, marked as chapters, or cut,
   from SponsorBlock).
3. Choose what the channel includes with **Include**, above its videos: Videos, Shorts, Live Streams, **Shorts
   Only** or **Everything**. Kinds left out are hidden and never downloaded (files already downloaded stay); the
   **Type** column shows each video's kind.
4. Tick the videos you want, or use **Uploaded** and the search box to narrow the list, then press **Start Download**.

**Naming**, chosen per channel:

| Naming | Where a video goes | Use with |
|---|---|---|
| **Video Title** (the default) | `Library\Channel\Video Title\Video Title.mkv`, its thumbnail as that folder's `poster.jpg` | a Jellyfin *Movies* or *Home Videos* library |
| **TV Episodes** | `Library\Channel\Season 2026\Channel - S2026E121401 - Video Title.mkv` (a season per year, episodes by upload date) | a Jellyfin *Shows* library |

When two videos of a channel share a title, the later one gets its upload date: `Livestream (2024-06-12)`.
Each video's `.nfo` file holds its title, description, date and YouTube ID, so Jellyfin shows them without
looking anything up, and the app recognizes videos that are already there.

**Shorts:** YouTube lists a channel's Shorts without their length or date, so the app looks them up one by one
after the listing (about a minute for 100 Shorts); the list fills in as they come.

**Deleted a video?** The app notices when a downloaded video's file is gone from the library folder (at the start,
when you pick a channel, when you come back to the window, or with **Refresh From Disk**): it's marked **Deleted**
and unticked, so it isn't downloaded again unless you tick it. A file put back is found again. **Clear Status** (a
right-click on selected videos) blanks a Failed, Unavailable or Deleted status.

**Keeping channels up to date:** **Check for New Videos** finds new uploads; those of the kinds a channel includes
are ticked by themselves. The Settings window can check every few hours while the app runs,
and `yt-arch --update-all` does a whole round without a window, for Windows Task Scheduler.

**Members-only or age-restricted videos:** choose a browser you're signed in to YouTube with in
**Settings ▸ YouTube Sign-In**.

### Staging, Transfer and the server

- **Staging** starts from qBittorrent's download folder (or any folder you choose). Each file gets a match and a
  new name; **Choose Match** fixes a wrong one. **Download IMDb Titles** fetches IMDb's free title list once, for
  IMDb IDs in the folder names. **Add to Ready Folder** makes the named copies; **Undo Last Run** takes them back.
  The original files are never renamed or moved.
- **Transfer** sends the Ready folder to a saved server (rsync through WSL, or SFTP) or to a folder such as a
  mounted share. **Preview** shows what would be sent.
- **Server** keeps your SSH servers. **Set Up Key Sign-In** (in a server's settings, or offered by **Connect**) asks
  for the password once, adds this PC's key to the server and from then on signs in without a password; it also
  gives WSL a copy for rsync. A server your PC's OpenSSH already trusts isn't asked about; a new one shows its key to
  trust. **Console** opens terminal tabs on them.
- **The file manager** (the Server page's Files card) works on the server itself:
  - **Getting around:** a clickable path (Ctrl+L to type one), **Back** and **Forward** (the mouse's side buttons,
    Alt+Left / Alt+Right), `..` for the folder above, and **Places**: Home, the Media Folder, Root, the Trash, and
    folders pinned or opened lately.
  - **Finding:** a filter as you type (Ctrl+I); Enter searches every folder below; Ctrl+H shows hidden files; the
    preview pane (Alt+P) shows pictures, text and a video's length.
  - **Changing:** cut, copy, paste and duplicate (done on the server, nothing goes through this PC), drag and drop
    onto folders, Places or the path, Delete to the **Trash** (with **Restore**), Shift+Delete for good, **Undo**
    (Ctrl+Z), renaming several files at once (F2), new folders and text files, **Compress** and **Extract**.
  - **With Windows:** drop files and folders from Explorer to upload them, drag items onto Explorer to download them.
  - **Properties** (Alt+Enter): a folder's size, how many files and folders it holds, dates, free space, and its
    permissions and owner, which can be changed.

### Torrents

Choose the **Engine**:

- **qBittorrent Web UI:** in qBittorrent, turn on **Tools ▸ Options ▸ Web UI**, set a user name and password, then
  press **Connect**.
- **Built-In Engine:** press **Start Engine**. Torrents download while the app runs and carry on where they stopped
  when it starts again. **Connection: Only Through the VPN** keeps them on the VPN's connection; while the VPN is
  off nothing is sent.

**Open in Staging** takes a finished torrent's folder to the Staging page.

**Search** looks through torrent sites with qBittorrent's search plugins (add or update them in qBittorrent's
Search tab). With qBittorrent connected its own search runs; otherwise the same plugins run here with Python. Pick a
category and all plugins or one; double-click a result to download it with the engine in use.

### The window

- **Cards:** **Hide** / **Show** folds a card. Drag a card by its title (or any empty part) to another place or into
  the other column. The padlock locks one card in place; **Lock Cards** in the header (or the View menu) locks them
  all.
- **Panels:** drag the edge between the columns, or the sidebar's edge; double-click it for the usual width.
- **Lists:** drag a column's edge to resize it, its heading to move it, click a heading to sort. Right-click a
  heading for **Reset Column Widths**.
- **Shortcuts:** right-click a command in any menu to change its shortcut, or see them all in
  **Settings ▸ Keyboard Shortcuts**.
- **View:** themes (hover over one to preview it), **Window Opacity**, units for sizes and speeds, and
  **Reset View Options**.

## Work in progress and to do

- **A new name.** *yt-arch* is a working name; the app gets its final name before the first release.
- **Real-world tests:** changing files on the real server and sending to it (transfer, library refresh), a torrent
  download with the VPN on, qBittorrent's Web UI, ExpressVPN connect and disconnect, Tailscale, DuckDNS and Nginx
  Proxy Manager.
- **Releases:** automatic builds on GitHub (the Windows exe and a Linux AppImage) and a release for every merge.
- **Linux:** a first build and tests.

<details>
<summary><b>Reference: command line, where things are kept</b></summary>

**Command line**

| Option | What it does |
|---|---|
| `--update-all` | Check every channel and download what's chosen, with no window, then quit (for Windows Task Scheduler). The log goes to `update-all.log` in the app data folder. |
| `--data-folder <folder>` | Use this app data folder for this run only. |
| `--sample` | Open made-up sample channels whose downloads are only simulated (nothing is saved). |
| `--check-sqlite` | Check that the IMDb title list can be read, print yes or no, and quit. |
| `--screenshot <file.png>` | Paint the window off-screen into a picture and quit (for these README pictures), with `--page`, `--theme`, `--size`, `--hover`, `--download`, `--settings-page` and more (`--help` lists them). |

**The app data folder** (chosen at the first start; **File ▸ Change App Data Folder** moves it):

| What | Where |
|---|---|
| Settings | `settings.json` |
| Channels and their videos | `channels.json` |
| yt-dlp, ffmpeg, Deno | `tools\` |
| The built-in torrent engine's torrents | `torrents\` |
| The IMDb title list | `imdb\` |

Passwords, keys and tokens (servers, qBittorrent, Jellyfin, DuckDNS, Nginx Proxy Manager) are kept in Windows
Credential Manager under `yt-arch/…`, never in a file.

</details>

<details>
<summary><b>Building from source</b></summary>

The app is C++20 with Qt 6 (6.5 or newer) and CMake. On Windows, with [MSYS2](https://www.msys2.org) (UCRT64):

```
pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja ^
          mingw-w64-ucrt-x86_64-qt6-base mingw-w64-ucrt-x86_64-qt6-svg mingw-w64-ucrt-x86_64-libssh2 ^
          mingw-w64-ucrt-x86_64-libvterm mingw-w64-ucrt-x86_64-libtorrent-rasterbar mingw-w64-ucrt-x86_64-boost
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

For the single self-contained exe, also install `mingw-w64-ucrt-x86_64-qt6-static` and configure with
`-DSTATIC_BUILD=ON -DCMAKE_PREFIX_PATH=/ucrt64/qt6-static`. libtorrent, libssh2, libvterm and OpenSSL are linked
in as static libraries.

**Code layout**

| Folder | What's there |
|---|---|
| `src/core` | No window code: channels and videos (`Library`), naming (`Naming`), `.nfo` files (`Nfo`), the yt-dlp engine and download queue, release names and IMDb matching (`ReleaseName`, `Imdb`, `Staging`), SSH and SFTP (`Ssh`), rsync (`Rsync`), service answers (`Services`). |
| `src/app` | The window and its pages, cards (`Cards`, `CardMover`), lists (`ListTable`), menus and shortcuts (`Shortcuts`), settings, themes, the built-in torrent engine (`BuiltinTorrents`), the terminal (`TerminalWidget`). |
| `resources` | The icon and small pictures the themes use. |
| `packaging` | The Windows icon and version info (`app.rc.in`), the icon tool, the Linux desktop entry. |

</details>

## License and credits

Copyright © 2026 cincottash. Licensed under the [GNU General Public License v3.0](LICENSE).

Built with [Qt](https://www.qt.io) (LGPL-3.0), [libtorrent](https://libtorrent.org), [libssh2](https://libssh2.org),
[libvterm](https://www.leonerd.org.uk/code/libvterm/) and [OpenSSL](https://www.openssl.org). Downloads from
YouTube are made by [yt-dlp](https://github.com/yt-dlp/yt-dlp) with [ffmpeg](https://ffmpeg.org) and
[Deno](https://deno.com), which the app fetches from their own releases. Sponsor segments come from
[SponsorBlock](https://sponsor.ajay.app).

Information courtesy of IMDb ([imdb.com](https://www.imdb.com)). Used with permission. The app uses IMDb's
non-commercial datasets, downloaded to your own PC.

The Dark Themes and Light Themes use colors from these open-source editor color schemes, adjusted for
readability as app themes: Nord, Dracula, Solarized, Gruvbox, One Dark / One Light, Tokyo Night, Catppuccin
(Mocha, Macchiato, Frappé, Latte), Rosé Pine (main, Moon, Dawn), Everforest, Kanagawa (Wave, Lotus), Ayu (Dark,
Mirage, Light), Palenight, Night Owl, Cobalt2, Synthwave '84, Tomorrow (Night and Day), Monokai and Zenburn.
Thanks to their authors.
