# MobileTexDBEditor
editor for renderware texture databases used by gta sa mobile / samp mobile clients.

made mostly for editing mobile `.txt/.dat/.toc` texture databases without converting whole pack through random android tools every time you need to replace one texture.

ui is fully rewritten to dear imgui + directx11. english is enabled by default, russian can be switched at any moment from language menu.

# demonstration

![demo](./demo.jpg)

# what it works with

the editor expects gta sa mobile texture database in this format:

```text
name.txt
name.<platform>.dat
name.<platform>.toc
```

for example:

```text
gta_int.txt
gta_int.dxt.dat
gta_int.dxt.toc
```

if database has several platform pairs (`dxt`, `etc`, `pvr`, `ps3`, or any other tag), editor finds all available `<name>.<platform>.dat/.toc` files and keeps them when rebuilding.

optional files next to the database are handled too:

```text
name.<platform>.sz     texture size table, rebuilt on save if the source database had one
name.<platform>.tmb    copied as is
```

this is made for mobile renderware texture databases, not classic pc gta sa `.txd` files.

# platforms and byte order

```text
dxt / etc / pvr / other   little-endian toc and dat headers
ps3                       big-endian toc and dat headers (tag is case-insensitive)
```

on ps3 the height field in the record header is stored as `2 * height` with the mip flag in the lowest bit, other platforms store the height directly with the mip flag in bit 15. dxt endpoints inside ps3 texel data are still little-endian. the editor takes care of all this itself.

if the toc size doesn't match the real dat size, editor doesn't refuse the database: it walks the dat in txt order and rebuilds the offsets (like the game does with a stale toc). every record hash must match its txt name, otherwise it's an error.

# supported formats

decoder currently understands:

```text
RGBA8888
RGBA4444
RGB565
DXT1
DXT5
```

rle-compressed records are supported.

pvrtc can be detected by format id, but decoding it is not implemented right now.

when texture was replaced or added, editor writes this texture back as `RGBA8888` with `mipmode=0`.

unchanged records are copied from original database byte-for-byte, so editor doesn't randomly recompress every texture in pack.

# editing

available operations:

```text
open database
replace selected texture
add new texture(s)
export selected texture to png
delete selected texture
save over the database (with .bak backups)
save rebuilt database to another folder
```

supported import images are handled through windows imaging component, currently normal use case is:

```text
.png
.jpg / .jpeg
.bmp
```

for samp mobile textures i recommend using png, especially if texture has alpha.

the texture list has a search box, a language menu and a preview with fit / actual size / zoom. the properties panel shows size, alpha mode, mip mode, platforms, preview source and the txt row of the selected texture.

# multi-select and batch actions

the texture list supports multiple selection: click, `Ctrl+click`, `Shift+click` and `Ctrl+A` (selects everything currently visible in the list, so it respects the search filter). with several textures selected the same buttons / shortcuts work on the whole selection:

```text
replace   asks for a folder, every selected texture is replaced by a file named <texture>.png/.jpg/.jpeg/.bmp from it
export    asks for a folder, every selected texture is saved as <texture>.png
delete    asks for confirmation, then removes all selected textures
```

after a batch the status line shows how many were done, how many had no matching file and how many failed. affiliates are skipped by replace (see below).

# texture rows (png= / img=)

new and replaced textures get a complete txt row:

```text
"name" width=64 height=64 png=<hash> img=<hash> mipmode=0 alphamode=2
```

```text
img=   hash32 over the RGBA8 pixels of the imported image
png=   hash32 over the bytes of the imported image file
```

`img=` is verified against real data (lossless textures). the `png=` rule is not verified; both values are only fingerprints of the source image. when replacing a texture the old `png=` / `img=` are updated instead of being left stale, `mipmode` is set to `0` and `alphamode` is kept (`2` if the row had none). if the file hash is not known, `png=` is dropped.

the Add dialog accepts several files at once; they go through the same replace-or-add batch as dropping files into the window.

# sorting the list

click a column header (name, size, alpha, state) to order the list by it. click again to reverse, a third time to return to the database order. name sorting ignores case and compares numbers by value (`tex2` before `tex10`); size sorts by pixel count; state follows the order new, modified, affiliate, original. sorting only changes what the list shows: entries, selection, batch actions and saved files are not affected.

# bulk add / replace

dropping several files into the window, or picking several in the Add dialog, opens a confirmation list before anything changes. it uses the same list style as the texture list: name, size and state (`Modified` = an existing texture gets replaced, `New` = it is added).

- replaced textures are listed first, then new ones. for a replacement the size column shows `current > new`; a `*` and a tooltip mark a resolution change.
- hover a name to see the file it comes from.
- every row has a checkbox: untick a file to leave it out. Apply shows how many files will be applied; Cancel (or Esc) changes nothing.

files that are not images are skipped and counted. while the list is open, shortcuts and further drops are ignored.

# affiliate textures

an affiliate row in the txt looks like `"smokeII_3" "affiliate=smoke"`. it is not a real texture, just a path to another texture: it has no image of its own and no record in the dat (its toc offset is -1); the game uses the image of the texture named in `affiliate=` (here `smoke`).

- the list and the properties panel show the size of the texture it uses, and the preview / export show that texture's image. affiliate -> affiliate chains are followed.
- selecting an affiliate shows `Uses image of: <name>` with a **Go to** button that selects and scrolls to that texture. selecting a normal texture lists the affiliates that use it (click a name to jump to it).
- **an affiliate itself is never replaced** (giving it an image of its own crashes the game). instead, adding a file named like an affiliate replaces **the texture it uses**:
  - adding a single file asks first: `"smokeII_3" is an affiliate, it uses the image of "smoke". Replace that texture with this image instead?`
  - in a bulk add/replace the row reads `smokeII_3  >  smoke` with the state `Via affiliate`, and the size column shows the target's current size against the new one.
  - every affiliate that uses that texture changes with it.
  - only one file may replace a texture: if a batch contains `smoke` and `smokeII_3`, the file named exactly like the texture wins and the other is listed as `Blocked` (hover for the reason). a file whose affiliate points to a missing texture is `Blocked` as well.
  - the Replace button on a selected affiliate and replace-from-folder still refuse affiliates (replace the texture it uses instead; use **Go to** in the properties panel).
- the row itself is saved unchanged, and its toc offset stays `-1` on every platform.

# saving

- **Save** (`Ctrl+S`) writes the changes over the database's own files (txt, dat, toc, sz, tmb). Files that did not change are not touched. Before a file is replaced the original is copied to `<name>.bak`, only if no backup exists yet, so the `.bak` always holds the original files from before your first save. Delete the `.bak` files if you want a fresh backup next time. After saving, the database is loaded again from disk (search, sort order and the selected texture are kept).
- **Save As** (`Ctrl+Shift+S`) writes a complete copy to another folder and leaves the source untouched. it refuses to write into the folder the database was opened from.

in both cases the new files are built first (in a temporary folder for Save), so a failed save doesn't leave a half-written database.

what happens when the database is rebuilt:

```text
1. creates new dat/toc (and sz, if the source had one) for every detected platform database
2. unchanged records are copied directly from source dat
3. replaced/new textures are written as rgba8888
4. deleted textures are skipped
5. toc offsets are rebuilt (affiliates keep -1)
6. txt is rebuilt while unknown lines/properties are preserved
7. new texture rows are appended
8. tmb files are copied
```

this is useful when you work with something like `gta_int.txt` or another big samp mobile texture pack and only changed several textures — rest of database doesn't get decoded and encoded for no reason.

# shortcuts

```text
Ctrl + O        open database
Ctrl + S        save (over the database, with .bak backups)
Ctrl + Shift+S  save as
Ctrl + R        replace selected texture(s)
Ctrl + I        add texture(s)
Ctrl + E        export selected texture(s)
Ctrl + A        select all visible textures
Delete          delete selected texture(s)
Esc             cancel the bulk add / replace list
```

`Ctrl+A` and `Delete` are ignored while you are typing in the search box.

you can also drag `.txt` database directly into editor window.

when database is already opened, dropping image files into window adds them as textures (or replaces textures with the same name, after confirmation).

# building

requirements:

```text
windows 10/11
visual studio 2022 / msvc build tools
cmake 3.24+
directx 11
```

imgui sources are already inside `vendor/imgui`, you don't need to download dear imgui separately.

build:

```bat
cmake --preset vs2022-x64
cmake --build --preset debug
```

or just open project folder in visual studio as cmake project and build `MobileTexDBEditor` target.

project uses c++20.

# dependencies

```text
dear imgui
imgui win32 backend
imgui dx11 backend
direct3d11
dxgi
windows imaging component
```

no external image dlls are required.

# project structure

```text
├── CMakeLists.txt
├── CMakePresets.json
├── README.md
├── LICENSE
├── demo.jpg
├── include/
│   ├── TextureDb.h        — mobile texdb parser / editor interface
│   └── ImageIO.h          — image loading, size probing and png export
├── src/
│   ├── main.cpp           — win32 window, dx11, imgui ui, localization, preview
│   ├── TextureDb.cpp      — txt/dat/toc parsing, texture decode and database rebuild
│   └── ImageIO.cpp        — wic image import/export
└── vendor/
    └── imgui/             — dear imgui + win32/dx11 backends
```

# how texdb is read

first editor opens `.txt` file and takes its basename.

then it searches same directory for matching platform databases:

```text
<basename>.<platform>.dat
<basename>.<platform>.toc
```

`.toc` contains dat size and offsets for texture records (a record offset of `-1` marks an affiliate).

editor checks toc/dat size (rebuilding offsets from the dat if they disagree), reads texture record headers and uses data from txt to build texture list. the txt must have the same number of textures as the toc.

for preview it tries available platform databases until texture can be decoded. platforms are tried in the order `dxt`, `etc`, `pvr`, then everything else.

record header contains hash, encoding, width, height and payload information. if stored mip chain flag is present, decoder still takes first/full-resolution mip for preview.

# renderware / samp mobile notes

this tool was made around actual gta sa mobile / samp mobile texture databases, including stuff like loading screens, hud elements, speedometers and other client textures.

mobile texture packs are not same thing as normal pc renderware txd workflow. here database is split into txt metadata + dat payload + toc offsets, sometimes with several platform variants.

that's why replacing texture is not just "open txd and save image" — dat and toc need to stay synchronized with txt entries and record offsets.

editor handles this rebuild automatically.

# limitations

```text
classic pc .txd is not supported
pvrtc decode is not implemented
edited textures are always written as rgba8888
mip generation inside output texdb is not implemented for edited textures, mipmode is set to 0
databases with dat larger than 4 GiB are not supported
save as requires another output folder; save overwrites the database in place (keeping .bak copies of the originals)
png= is only a fingerprint of the imported file, its exact rule is not verified
```

writing everything as rgba8888 is intentional for now. it gives predictable result for custom samp mobile ui / loading textures and doesn't introduce extra dxt compression artifacts, but database can become bigger if you replace many compressed textures.
