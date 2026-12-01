# Mothership theme packs

A pack supplies the compositor and Panel appearance together with a named GTK4 application theme. Classic supplies the built-in shell fallback and the Mothership Analog client theme. Atlas pairs an ivory instrument chassis, smoked displays and a recessed group well with Mothership Atlas client controls. Both ship Chakra Petch for controls and Black Ops One for display labels through the shell's bundled fonts.

## Install and select

Run the following tasks from the project root in the `panel-native` devenv profile. Pass a local directory in `PACK`. The default is `themes/classic`.

| Task | Result |
| --- | --- |
| `task theme:validate PACK=themes/atlas` | Check the manifest, both theme components, CSS, local references and artwork in temporary storage. |
| `task theme:install PACK=themes/atlas` | Install a versioned copy and register the GTK names `Mothership-Atlas` and `Mothership-Atlas-Framed`. |
| `task theme:select PACK=themes/atlas` | Install the pack and select its shell for subsequent WM and Panel startups. |
| `task theme:apply PACK=themes/atlas` | Install and select the shell, set the GTK4 client default and publish its light or dark preference through the existing desktop settings. |

Native candidates include the standalone tool and both packs. From a candidate directory, run `./mothership-theme validate /path/to/my-theme` or `./mothership-theme apply themes/atlas`.

For example, validate your own pack with `devenv shell --offline --profile panel-native -- task theme:validate PACK=/path/to/my-theme`. An invalid pack returns a nonzero exit status. To try only the client theme, install the pack and launch a new GTK4 process with `GTK_THEME=Mothership-Atlas`. The Framed variant suppresses standard GTK title buttons for compositor-decorated windows. Applications own their custom header actions. [GTK launch details](classic/README.md#use-the-mothership-frame)

The installer keeps snapshots under `$XDG_DATA_HOME/mothership-wm/packs` and creates GTK discovery links in `$XDG_DATA_HOME/themes`. Unmodified installations from the former Analog installer migrate on the next Classic install. A name collision with a customized installation reports the existing path. Shell selection lives in `$XDG_CONFIG_HOME/mothership-wm/shell-theme`. Both processes also accept `MOTHERSHIP_THEME_PACK=/absolute/pack/directory` at startup for development. User map, icon and wallpaper preferences take precedence over pack defaults. [Theme boundary](../docs/architecture/README.md#gtk-theme-boundary)

## Write a pack

Copy [the Atlas manifest](atlas/pack.json) or [the Classic manifest](classic/pack.json). Supply these three files at minimum.

| File | Contract |
| --- | --- |
| `pack.json` | Schema 1. Set `id`, `gtk_theme`, `gtk_scheme`, and `shell`. IDs and GTK names start with an ASCII letter, followed by up to 63 letters, digits, underscores or hyphens. Use a unique GTK name. |
| `shell.css` | GTK4 CSS for Panel widgets. Use the shared `@mht_*` colors. The [base stylesheet](panel-base.css) identifies selectors. The compositor reads the same manifest directly. |
| `gtk-4.0/gtk.css` | The client theme entry point. Use standard GTK4 selectors. Import `mothership-palette.css` here to use the same color roles. Validation and installation generate that file. |

Set `gtk_scheme` to `light` or `dark`. Set `shell.finish` to `glass` or `machined`, and provide single font family names for `ui_font` and `display_font`. Each entry of `shell.colors` is a six-digit RGB hex value.

| Color roles | Used for |
| --- | --- |
| `metal`, `metal_ink`, `edge` | Chassis, lettering on metal and bevel edges |
| `well`, `glass`, `text` | Recessed group interior, displays and display lettering |
| `member_edge`, `header`, `header_ink` | Window boundary and inactive title bar |
| `active_header`, `active_ink`, `focus`, `accent` | Active title, title lettering, keyboard focus and emphasis |
| `map_text`, `map_border` | Fleet map defaults |

Optional artwork lives in `assets/`. The native renderers slice `frame.png` at 48 px on each side, 75 px at the top and 45 px at the bottom. The center stays open. They slice `key.png` at 12 px on each side, 8 px at the top and 10 px at the bottom. Both images need a positive-sized center. `wallpaper.png` supplies the default map background (up to 4096 px per side). `flagship.png` and `cutter.png` supply hull plating, bow up, with transparent surroundings. GTK widget assets and optional `gtk-dark.css` and `settings.ini` belong under `gtk-4.0/`.

Keep CSS references relative to the pack. GTK's built-in theme resource imports are supported. Pack data must be regular files, with at most 8 MiB per file, 64 MiB total and 1024 files. The three required files have a 1 MiB limit each. Run `task theme:test` on a test display for native GTK rendering and install checks. The WM profile provides `task wm:test-theme` for compact and large compositor frames. The [Atlas review](../docs/explorations/atlas-shell-review.html) records the design reference.
