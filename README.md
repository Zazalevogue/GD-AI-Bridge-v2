# GD AI Bridge

A Geode mod that lets **any AI** read and edit levels in the Geometry Dash editor.
Ask Claude, ChatGPT or any other AI to build, inspect or change your level, and watch it happen live in the editor.

**v0.4.0 targets Geometry Dash 2.2091 and Geode 6.0.0 (Windows, macOS).** Geode 6 mods cannot load on Geode 5, so GD 2.2081 users must stay on v0.2.0.

> [!NOTE]
> **Status of this port:** the Node adapter and offline mode are tested (`cd mcp && npm test`). The C++ mod was updated but **not compiled or run** against the Geode 6.0.0 SDK or on macOS yet; see "Validation still required" below.

> [!WARNING]
> **On Geometry Dash 2.209 / 2.2091, use it without the mod for now.** The 2.209 update (15 October 2026) changed the game's internals, and Geode doesn't support it yet (support is in development as Geode v6).
> Running the mod on 2.209+ can crash the game or damage the level the AI is working on.
> **Please remove `ribomdev.gd-ai-bridge.geode` from your `geode/mods` folder** (on 2.209+ the Geode button in the main menu is hidden, so delete or move the file instead of disabling it in-game).
>
> **What still works on 2.209+, without the mod or Geode** (just the AI connection from [step 2](#2-connect-your-ai)):
> - **Offline mode** – close the game and the AI creates and edits levels directly in your save file (tested on 2.209)
> - **Level files** – the AI saves a level as a `.gdlvl` file on your Desktop, and you import it in game with the *Import* button – even while the game is running
>
> Live editing and AI playtests come back with a mod update as soon as Geode supports 2.209+.

### What to do, depending on your Geometry Dash version

Steam updates the game automatically, so most players are on 2.209 or newer (check the version in the bottom corner of the main menu settings, or just assume 2.209+).

| | Geometry Dash 2.209 / 2.2091 (most players) | Geometry Dash 2.2081 (not updated) |
| --- | --- | --- |
| **New here** | Skip [step 1](#1-install-the-mod) (no mod, no Geode needed). Install Node.js and do [step 2](#2-connect-your-ai). | Do steps 1 and 2 – everything works. |
| **Already using GD AI Bridge** | Remove the mod file from `geode/mods`, then fully restart your AI app – it picks up the new adapter by itself. Your AI config stays the same. | Nothing to change. |
| **What the AI can do** | Build with the game closed (offline mode), or save `.gdlvl` files you import. No live editing or playtests yet. | Everything: live editing, playtests, offline mode, level files. |

## What's new in v0.4.0: the AI can use other mods

Until now the AI could only *list* other mods. It can now work with any installed Geode mod, without that mod being changed:

- **See** which mods are installed, their options, and which buttons/tabs they added to the editor (`gd_mods`, `gd_mod_settings`, `gd_ui`)
- **Change their settings** like you would in their settings page (`gd_set_mod_setting`)
- **Click their buttons and tabs** (`gd_ui_activate`) and **tap or drag** in the editor for pointer-based tools such as brushes (`gd_ui_touch`)
- **Named capabilities**: a mod can describe actions in its `mod.json` that the AI runs with `gd_call_capability` (see [docs/EXTENSION_PROTOCOL.md](docs/EXTENSION_PROTOCOL.md))
- New mod setting **Allow controlling other mods** (on by default). Turn it off and the AI can still list mods but cannot change or click anything.

> [!IMPORTANT]
> **The new tools only appear if your AI runs the new adapter.** `npx -y gd-ai-bridge-mcp` downloads the *published* adapter, which does not have them. After building this version, either publish it (`cd mcp && npm publish`) or point your AI at the local copy:
> `cd mcp && npm install`, then use `"command": "node", "args": ["<full path>/mcp/index.js"]` in the MCP config (Claude Code: `claude mcp add -s user geometry-dash -- node <full path>/mcp/index.js`). Restart the AI app.

How the AI is expected to use a mod it has never seen (for example a brush mod): `gd_mods` to find its id, `gd_mod_settings` for its options, `gd_ui` with `mod=<id>` and `interactive=true` to find its buttons (open its editor tab first with `gd_ui_activate`, then list again), `gd_ui_activate` to pick a tool, `gd_ui_touch` to draw, then `gd_map` / `gd_get_objects` to check the result.

Limits: this drives what a user could do by hand (settings, buttons, taps). It cannot call a mod's internal C++ functions, and a mod that draws its own non-node UI is invisible to `gd_ui`.

## What's new in the AI adapter 0.2.1

The mod is still v0.2.0 – only the AI connection was updated, and you get it automatically (`npx` always downloads the newest adapter; just restart your AI app).

- **Level files** – the AI can save the level it built as a `.gdlvl` file on your Desktop, and you import it in Geometry Dash 2.209+ with the *Import* button – even while the game is running
- **Works on Geometry Dash 2.209 / 2.2091 without the mod** – offline mode (the AI builds while the game is closed) is tested on 2.209 saves, so you can keep using AI while Geode support for 2.209 is on its way
- **Guide for the new GD version** – see [what to do, depending on your Geometry Dash version](#what-to-do-depending-on-your-geometry-dash-version)

## What's new in v0.2.0

- **Build much faster** – new tools fill areas, draw lines of objects, copy/repeat sections, move and edit objects in one step instead of placing every block separately
- **AI tests its own levels** – plays the level with planned inputs (up to 4x speed) and reports where and on what the player died
- **Measured physics** – jump heights and lengths per speed, pads, orbs and ship, so the AI builds beatable jumps on the first try
- **ASCII map + compact object list** – the AI sees the level layout for a fraction of the tokens
- **Works while minimized** – in the editor the game keeps running in the background
- **Offline mode** – with the game closed, the AI can list, create and edit your local levels directly in the save file (with automatic backups)

Coming from v0.1.0? See [Updating](#updating-from-an-older-version).

## What the AI can do

- **Build fast** – place single objects, or fill areas, draw lines, copy and repeat whole sections in one step
- **See the level** – a cheap ASCII map of any area, plus a compact object list
- **Test its own work** – play the level with planned inputs and get back where and on what the player died
- **Know the physics** – jump heights and lengths per speed, pads, orbs and ship, measured in-game
- **Work in the background** – the game keeps running while minimized in the editor
- **Work with the game closed** – list, create and edit your local levels directly in the save file
- **Make level files** – save a level as a `.gdlvl` file to import in Geometry Dash 2.209+

Everything the AI does is a normal editor action, so Ctrl+Z works as usual.

> AI testing is for checking your level while you build. Verifying a level for upload is up to you – the mod never verifies levels.

## Installation

### 1. Install the mod

1. Install [Geode](https://geode-sdk.org) if you don't have it yet.
2. Download `ribomdev.gd-ai-bridge.geode` from the [latest release](https://github.com/RibomX/GD-AI-bridge/releases/latest).
3. Put it into your `Geometry Dash/geode/mods` folder (in game: Geode menu → settings icon → *Open Mods Folder*).
4. Restart Geometry Dash.

#### Updating from an older version

1. Close Geometry Dash.
2. In the mods folder, delete the old `ribomdev.gd-ai-bridge.geode` (and any `ribomdev.gd-ai-bridge (1).geode`). Keep only the new file – if there are two, Geode may load the old one.
3. Start the game. In the mod list you should see the new version.

Your AI connection doesn't need any changes: `npx` downloads the newest adapter automatically.

> Geode's mod index does not accept mods that use AI to place objects, so this mod is only available here on GitHub.

### 2. Connect your AI

Install [Node.js](https://nodejs.org) (the LTS version), then pick your AI below.

#### AI in the terminal – one command

Run the command for your AI once in a terminal, then restart the AI.

**Claude Code**

```bash
claude mcp add -s user geometry-dash -- cmd /c npx -y gd-ai-bridge-mcp
```

**Gemini CLI**

```bash
gemini mcp add -s user geometry-dash cmd /c npx -y gd-ai-bridge-mcp
```

**Codex CLI**

```bash
codex mcp add geometry-dash -- cmd /c npx -y gd-ai-bridge-mcp
```

#### AI apps – paste into the config file

1. Open the app's MCP config file:

   | App | Where |
   | --- | --- |
   | Claude Desktop | *Settings → Developer → Edit Config* |
   | Cursor | *Settings → MCP → Add new MCP server* |
   | LM Studio | *Program* tab → *Install* → *Edit mcp.json* |

2. Look at what's inside and pick the matching case.

   **The file is empty, or only contains `{}`** – replace everything with:

   ```json
   {
     "mcpServers": {
       "geometry-dash": {
         "command": "cmd",
         "args": ["/c", "npx", "-y", "gd-ai-bridge-mcp"]
       }
     }
   }
   ```

   **The file already has `"mcpServers"` with other servers** – don't paste a second `{ ... }` block.
   Add only the `"geometry-dash"` entry inside the existing `"mcpServers"`, and put a comma between it and the next server:

   ```json
   {
     "mcpServers": {
       "geometry-dash": {
         "command": "cmd",
         "args": ["/c", "npx", "-y", "gd-ai-bridge-mcp"]
       },
       "some-other-server": {
         "command": "...",
         "args": ["..."]
       }
     },
     "preferences": { "...": "..." }
   }
   ```

   Everything outside `"mcpServers"` (like `"preferences"` above) stays exactly as it was.

   You can also add it *after* the other servers. Either way, the rule is: **every server's closing `}` needs a comma, except the last one.**

   **The file has other settings but no `"mcpServers"`** – add `"mcpServers"` as the first entry, with a comma after it:

   ```json
   {
     "mcpServers": {
       "geometry-dash": {
         "command": "cmd",
         "args": ["/c", "npx", "-y", "gd-ai-bridge-mcp"]
       }
     },
     "preferences": { "...": "..." }
   }
   ```

3. Save the file and fully restart the app (Claude Desktop: right-click its tray icon → *Quit*, then open it again).

> **VS Code** uses `.vscode/mcp.json` and the key is `"servers"` instead of `"mcpServers"`; the `"geometry-dash"` entry is the same.

> **Careful:** a single missing comma or extra `}` stops the app from loading *any* MCP server. If nothing shows up after the restart, check the commas and braces first.

### 3. Use it

**Live (game open):** open a level in the editor and ask your AI something like *"build me a short neon level with a ship part, and test that it's beatable"*.
You can minimize the game while the AI works – in the editor it keeps running (mod setting *Keep running when minimized*).

**Offline (game closed):** close Geometry Dash completely and ask your AI to *"create a new level called Neon Run and build ..."*. It edits your save file directly; you'll see the level next time you start the game.
Before its first change, the AI backs up your save file as `CCLocalLevels.dat.gdaibridge-backup-<date>` next to it (`%LOCALAPPDATA%\GeometryDash`; the last 5 are kept).
Playtests need the game, so offline the AI can build but not test.

> Don't start the game while the AI is editing offline. The AI stops writing as soon as it sees the game running, but the game would overwrite changes made after it started.

## Troubleshooting

| Problem | Fix |
| --- | --- |
| "Geometry Dash is running but the mod doesn't answer" | The mod isn't installed / enabled, or an old copy is loaded (see [Updating](#updating-from-an-older-version)). |
| "Game did not respond in time" | The game is loading or a popup is open; try again. If you turned off *Keep running when minimized*, restore the window. |
| "Not in the level editor" | Open a level in the editor, or close the game completely to work offline. |
| A level made offline doesn't show up | Start the game only after the AI is done. Your previous save file is in the backups next to it. |
| Port 7312 is taken | Change the port in the mod settings, restart the game, and set `GD_BRIDGE_URL` (e.g. `http://127.0.0.1:7400`) in the MCP config's `env`. |

---

## For developers

### API

The mod runs a small JSON API on `127.0.0.1:7312`, so anything that can make HTTP requests can use it, not just MCP clients:
function-calling models (OpenAI, Gemini, Ollama, ...) or your own scripts.

`GET /` returns the endpoint list, the coordinate system, common object IDs and measured physics, so an AI can discover everything it needs with one request.

| Method | Path | Body / query |
| --- | --- | --- |
| GET | `/status` | – |
| GET | `/objects` | `x_min`, `x_max`, `offset`, `limit`, `raw=1`, `format=compact` |
| GET | `/map` | `x_min`, `x_max`, `y_min`, `y_max` – ASCII map, one character per block |
| GET | `/selection` | `raw=1` |
| GET | `/level-string` | – |
| POST | `/objects` | `{"objects": [{"id": 1, "x": 15, "y": 15}]}` or `{"raw": "1,1,2,15,3,15;"}` |
| POST | `/objects/fill` | `{"id": 1, "x1": 15, "y1": 15, "x2": 285, "y2": 75, "step"?: 30}` |
| POST | `/objects/line` | `{"id": 8, "x1": 300, "y1": 15, "x2": 600, "step"?: 30 \| "count"?: 5}` |
| POST | `/objects/copy` | `{"uids": [...] \| "region": {...}, "dx": 300, "dy"?: 0, "times"?: 3}` |
| POST | `/objects/move` | `{"uids": [...] \| "region": {...}, "dx": 30, "dy": 0}` |
| POST | `/objects/update` | `{"uids": [...] \| "region": {...}, "set": {"rotation": 90, "props": {"21": 3}}}` |
| POST | `/objects/delete` | `{"uids": [12, 13]}` or `{"region": {"x_min": 0, "x_max": 300}}` |
| POST | `/select` | `{"uids": [12]}` |
| GET | `/mods` | – (other mods: id, name, version, state, settings, UI nodes) |
| GET | `/mods/settings` | `mod` |
| POST | `/mods/settings` | `{"mod": "id", "key": "setting", "value": ...}` |
| GET | `/ui` | `mod`, `contains`, `kind`, `interactive=1`, `root`, `depth`, `limit`, `offset`, `include_hidden=1` |
| POST | `/ui/activate` | `{"id": "mod.id/node"}` or `{"path": "3/0/2"}`, `state`? |
| POST | `/ui/touch` | `{"x": 400, "y": 300}` or `{"points": [{"x":..,"y":..}], "space"?: "screen" \| "level", "per_frame"?: 1}` or `{"id": ...}` |
| POST | `/capabilities/call` | `{"mod": "id", "capability": "id", "input": {...}}` |
| POST | `/undo` | – |
| POST | `/playtest` | `{"action": "start"}` / `{"action": "stop"}` |
| POST | `/test` | `{"inputs": [{"x": 255}, {"x": 900, "release": 1100}], "until_x"?, "speed"?: 1-4, "path_step"?}` |

Object fields: `id`, `x`, `y`, `rotation`, `scale`, `scale_x`, `scale_y`, `flip_x`, `flip_y`, `groups`, and `props` for any other raw GD property (e.g. `{"21": 3}` sets the main color channel).
A `region` is `{"x_min", "x_max", "y_min", "y_max"}` (all optional). Fill, line and copy create at most 10 000 objects per request.
Units: 1 block = 30; grid cell centers are 15, 45, 75, ...; y = 15 is the first row above the ground.

Every change is one normal undo step, so Ctrl+Z works as usual – except `update`, which replaces the objects (they get new uids) and takes two undo steps.
Objects brought back by undo get new uids, so fetch them again before referring to them.

`/test` plays the level with the given inputs (a press without `release` is a tap) and answers when the run ends:
`result` (`passed` / `died` / `stopped` / `timeout`), position, `progress_percent`, `objects_near_death` and the player `path`.

Offline mode lives in the MCP adapter ([`mcp/offline.js`](mcp/offline.js)), not in the mod: with the game closed it serves the same routes from the save file, plus `GET /levels`, `POST /levels/open`, `POST /levels/create` and `POST /levels/export` (writes a `.gdlvl` file: the level's plist dict, gzipped and url-safe base64, as exported by GD 2.209).

Example:

```bash
curl -X POST http://127.0.0.1:7312/objects -d "{\"objects\":[{\"id\":1,\"x\":15,\"y\":15},{\"id\":8,\"x\":45,\"y\":15}]}"
```

### macOS

- MCP config (no `cmd /c` on macOS): `claude mcp add -s user geometry-dash -- npx -y gd-ai-bridge-mcp`; for Claude Desktop use `"command": "npx", "args": ["-y", "gd-ai-bridge-mcp"]`.
- Offline mode looks for `~/Library/Application Support/GeometryDash/CCLocalLevels.dat` (conventional location, **unverified** on 2.2091). If it differs, set `GD_SAVE_PATH` in the MCP config `env`.
- Build: `./build.sh` (needs Geode CLI >= 4.0.0 and `GEODE_SDK`).
- Minimum macOS version: **not established** from a verifiable source; Geode 6.0.0 release notes mention an Intel macOS crash fix, so both architectures are targeted but unconfirmed.

### Safety options (v0.3.0)

Every write route accepts `{"dry_run": true}` (preview, nothing changed). Deleting/updating more than 500 objects or over half the level requires `{"confirm": true}`. Offline mode backs up the save file before its first write, takes a lock, and refuses to write while the game may be running. `.gdlvl` export refuses to overwrite unless `{"overwrite": true}`.

### Other mods

`GET /mods`, `GET /mods/settings`, `GET /ui` read; `POST /mods/settings`, `/ui/activate`, `/ui/touch`, `/capabilities/call` act (they need the setting *Allow controlling other mods*). All of them take `{"dry_run": true}` where it makes sense. Node `x`/`y` from `/ui` are screen points (origin bottom-left) and are what `/ui/touch` uses by default; `"space": "level"` converts level coordinates (like `/objects`) with the editor's zoom and scroll. Mods can also announce named actions: see [docs/EXTENSION_PROTOCOL.md](docs/EXTENSION_PROTOCOL.md).

### Validation still required

Compile with the Geode 6.0.0 SDK, then test in GD 2.2091 on macOS (Apple Silicon and Intel) and Windows. Written without the SDK headers and therefore unverified until compiled:

- the original points: bindings of 2.2091 for `createObjectsFromString`, `UndoObject`, `EditorUI` calls and `ModMetadata::getRawJSON`;
- v0.4.0 (`src/Interop.cpp`): `Mod::getSetting(key)` with `save`/`load` on the returned setting, `Mod::setSettingValue<T>`, `CCTouch::setTouchInfo`, `CCTouchDispatcher::touches(CCSet*, CCEvent*, unsigned)`, `GJBaseGameLayer::m_objectLayer`, `Loader::getModById`, and that `queueInMainThread` called from inside a queued function runs on the next frame;
- the `$override` markers added to the hooks in `main.cpp` and `Tester.cpp` (Geode 6 needs them for a hook to be installed);
- in game: a button found with `gd_ui` really reacts to `gd_ui_activate`, and a stroke sent with `gd_ui_touch` reaches the other mod's tool.

### Security

The server listens on `127.0.0.1` only. Requests that carry an `Origin` header (web pages) or a foreign `Host` header (DNS rebinding) are rejected, so websites open in your browser cannot touch your levels.

### Working on the MCP adapter

The adapter lives in [`mcp/`](mcp) and is published to npm as `gd-ai-bridge-mcp`. To run it from source:

```bash
cd mcp
npm install
```

Claude Code picks up the local copy automatically from [`.mcp.json`](.mcp.json) when you open this folder.

### Building the mod

Requirements: Visual Studio 2022 Build Tools (MSVC 19.44+), CMake, Ninja, Geode CLI + SDK.

```bash
build.bat
```

This builds `build/ribomdev.gd-ai-bridge.geode` and installs it into your Geode mods folder.

### Releasing

1. Bump `version` in `mod.json` and `mcp/package.json`, run `build.bat`.
2. `cd mcp && npm publish`
3. Create a GitHub release and attach `build/ribomdev.gd-ai-bridge.geode`.

## License

[MIT](LICENSE)
