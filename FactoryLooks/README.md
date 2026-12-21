# Factory looks

Every look file in these two folders is compiled into its product as a factory
look ("Hainstorm collection" in the Looks library):

- `LyricVideoMaker/*.xml`: Lyric Video Maker
- `AudioPlayground/*.xml`: Audio Playground

To make one of your own looks a factory look:

1. Save the look in the app (Looks > Save look).
2. Copy its file here from your library:
   - macOS: `~/Library/Hainstorm/<product>/Presets/<name>.xml`
   - Windows: `%APPDATA%\Hainstorm\<product>\Presets\<name>.xml`
3. Build again (`./build-mac.sh`, `build-windows.ps1`, or your development build).
4. Delete your own copy of the look. A factory look's name is its own, so the
   app would rename your copy "<name> (2)" the next time it starts.

The look's name is the `name` in the file, not the file's name. The files are
listed in file-name order, after the looks written in `Source/PresetManager.cpp`.
A file with the name of one of those replaces it. Controls that a file leaves
out take their default values.

This folder is the only way to add or change a factory look. In the app they
cannot be changed: saving a look under a factory look's name saves it beside
it as "<name> (2)", a factory look cannot be deleted, and a file with a
factory look's name in the user's `Presets` folder becomes a look of the
user's own, "<name> (2)".

A look does not carry a custom font file or a LUT: those belong to a project.

Keep one `Presets` folder's worth of files small: each file is compiled into
both products (preset banks list both products' factory looks).
