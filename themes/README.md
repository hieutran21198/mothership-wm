# Mothership theme packs

A pack supplies the compositor and Panel appearance together with a named GTK4 application theme. Classic supplies the built-in shell fallback and the Mothership Analog client theme. Atlas pairs an ivory instrument chassis, smoked displays and a recessed group well with Mothership Atlas client controls. Both ship Chakra Petch for controls and Black Ops One for display labels through the shell's bundled fonts.

## Install and select

Press **T** on Home to [preview and switch the shell theme live](../docs/software-knowledges/flows/use-gtk-application-theme.md#switch-the-shell-theme-from-home).
Classic and Atlas are bundled, and packs registered by the installer also
appear in the switcher.

Run the following tasks from the project root. They automatically use the offline `panel-native` profile when the shell lacks GTK4 development files. Pass a local directory in `PACK`. The default is `themes/classic`.

| Task | Result |
| --- | --- |
| `task theme:validate PACK=themes/atlas` | Check the manifest, both theme components, CSS, local references and artwork in temporary storage. |
| `task theme:install PACK=themes/atlas` | Install a versioned copy and register the GTK names `Mothership-Atlas` and `Mothership-Atlas-Framed`. |
| `task theme:select PACK=themes/atlas` | Install the pack and select its shell for subsequent WM and Panel startups. |
| `task theme:apply PACK=themes/atlas` | Install and select the shell, set the GTK4 client default and publish its light or dark preference through the existing desktop settings. |

Native candidates include the standalone tool and both packs. From a candidate directory, run `./mothership-theme validate /path/to/my-theme` or `./mothership-theme apply themes/atlas`.

For example, validate your own pack with `task theme:validate PACK=/path/to/my-theme`. An invalid pack returns a nonzero exit status. To try only the client theme, install the pack and launch a new GTK4 process with `GTK_THEME=Mothership-Atlas`. The Framed variant suppresses standard GTK title buttons for compositor-decorated windows. Applications own their custom header actions. [GTK launch details](classic/README.md#use-the-mothership-frame)

The installer keeps snapshots under `$XDG_DATA_HOME/mothership-wm/packs` and creates GTK discovery links in `$XDG_DATA_HOME/themes`. Unmodified installations from the former Analog installer migrate on the next Classic install. A name collision with a customized installation reports the existing path. Shell selection lives in `$XDG_CONFIG_HOME/mothership-wm/shell-theme`. Both processes also accept `MOTHERSHIP_THEME_PACK=/absolute/pack/directory` at startup for development. User map, icon and wallpaper preferences take precedence over pack defaults. [Theme boundary](../docs/architecture/README.md#gtk-theme-boundary)

## Write a pack

A pack is data. It supplies a palette and a finish, and the shell draws every frame, key, display and ship from them. A pack does not supply pictures of shell parts, so replacing the pack re-skins the whole shell at any size and output scale.

Copy [the Atlas manifest](atlas/pack.json) or [the Classic manifest](classic/pack.json). Supply these three files at minimum.

| File | Contract |
| --- | --- |
| `pack.json` | Schema 1. Set `id`, `gtk_theme`, `gtk_scheme`, and `shell`. IDs and GTK names start with an ASCII letter, followed by up to 63 letters, digits, underscores or hyphens. Use a unique GTK name. |
| `shell.css` | GTK4 CSS for Panel widgets. Take colors from the `@mht_*` roles, so a palette edit reaches these rules too. The [base stylesheet](panel-base.css) identifies selectors. The compositor reads the same manifest directly. |
| `gtk-4.0/gtk.css` | The client theme entry point. Use standard GTK4 selectors. Import `mothership-palette.css` here to use the same color roles. Validation and installation generate that file. |

Atlas and Classic also import `mothership-widgets/mothership-widgets.css`.
The theme tool includes the [shared GTK4 styles and symbolic artwork](gtk-widgets)
in the installed snapshot when a pack uses that import and has no local copy.
Edit the palette in `pack.json` for color changes and the shared stylesheet for
changes that apply to both packs. A pack can also supply its own GTK styles.

Set `gtk_scheme` to `light` or `dark`, and provide single font family names for `ui_font` and `display_font`.

### Finish

`shell.finish` selects how the shell draws its hardware.

| Finish | Drawing |
| --- | --- |
| `glass` | Translucent overlays with projected 45° corner marks and flat keys. Window frames are solid dark metal. |
| `machined` | Opaque metal plates with a lathe sheen, a light top edge and a dark lower lip. Displays are recessed, keys are raised caps and labels are engraved. The map frame is a plate with a header bar, and ship labels are printed on the map with a leader. |

The machined finish has two optional switches, both on by default: `shell.fasteners` draws the slotted fasteners and `shell.grain` draws the brushed lines.

### Colors

Each entry of `shell.colors` is a six-digit RGB hex value. The shell derives every other tone, such as bevels, lips and quiet captions, by mixing these roles.

| Required roles | Used for |
| --- | --- |
| `metal`, `metal_ink`, `edge` | Chassis, lettering on metal, outlines and dividers |
| `well`, `glass`, `text` | Recess floors, displays and display lettering |
| `member_edge`, `header`, `header_ink` | Window boundary, inactive title surface and its lettering |
| `active_header`, `active_ink` | Focused title surface and its lettering |
| `focus`, `accent` | Signal for focus, selection and active marks on displays; amber emphasis and attention |
| `map_text`, `map_border` | Fleet map defaults |

| Optional roles | Used for | Default |
| --- | --- | --- |
| `primary` | Face of a primary key such as Send, Save and Connect | `accent` |
| `focus_metal` | Focus marks drawn on metal, and map signals on a light map | `focus`, darkened |
| `ok`, `warn`, `danger` | Status: healthy or connected, warning, error or critical | `#76E0AE`, `#F7BE69`, `#FF343E` |
| `link` | Linked-device marks, such as Bluetooth | `#A88CFF` |
| `ice` | A Node in [Cryosleep](../docs/software-knowledges/flows/run-node-reactor-and-cryosleep.md): stasis brackets, tag compartment and Thaw | `#CCEDFF` |

Validation rejects a palette whose pairs cannot be read: lettering on its surface needs a contrast of 4.5:1 (`metal_ink` on `metal`, `text` on `glass`, `header_ink` on `header`, `active_ink` on `active_header`), and signals need 3:1 (`accent` and `focus` on `glass`). The machined finish also needs `focus_metal` on `metal` at 3:1 and `metal_ink` on `active_header` at 4.5:1.

### Artwork

`assets/wallpaper.png` supplies the default map background, up to 4096 px per side. It is the only image the shell reads from a pack. GTK widget assets and optional `gtk-dark.css` and `settings.ini` belong under `gtk-4.0/`.

Keep CSS references relative to the pack. GTK's built-in theme resource imports are supported. Pack data must be regular files, with at most 8 MiB per file, 64 MiB total and 1024 files. The three required files have a 1 MiB limit each. Run `task theme:test` on a test display for native GTK rendering and install checks. The WM profile provides `task wm:test-theme` for compact and large compositor frames. The [Atlas preview](../docs/software-knowledges/system/atlas-shell-preview.html) records the design reference.

## Shell paint code

Native paint code takes its colors only from the palette in [paint.h](../internal/shellpaint/paint.h), with `shell_mix()` for tones in between. Neutral black and white are allowed for shadows and highlights. `task theme:lint` reports any other color literal.
