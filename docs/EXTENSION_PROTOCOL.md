# GD AI Bridge extension protocol (v1)

Two levels of interop:

1. **Generic, no cooperation needed.** Any installed Geode mod can be inspected and driven with the bridge's
   generic tools: `GET /mods`, `GET /mods/settings`, `POST /mods/settings`, `GET /ui`, `POST /ui/activate`,
   `POST /ui/touch` (MCP: `gd_mods`, `gd_mod_settings`, `gd_set_mod_setting`, `gd_ui`, `gd_ui_activate`,
   `gd_ui_touch`). A mod's nodes are recognised by their Geode node IDs (`"name"_spr` gives `mod.id/name`).
2. **Declared capabilities (this document).** A mod describes named, documented actions for the AI. Nothing is
   required: a mod that declares nothing is reported with integration `none` and stays usable through level 1.

Acting on other mods needs the bridge setting **Allow controlling other mods** (on by default).

## Declaration

In the other mod's `mod.json`:

```json
"data": {
  "gd-ai-bridge": {
    "protocol": 1,
    "capabilities": [
      {
        "id": "open-brush-tab",
        "description": "Open the brush tab of the editor",
        "action": { "type": "ui_activate", "node": "my.mod/brush-tab-button" }
      },
      {
        "id": "set-brush-size",
        "description": "Brush size in blocks (input: {\"value\": number})",
        "input_schema": { "type": "object", "properties": { "value": { "type": "number" } } },
        "action": { "type": "setting", "key": "brush-size" }
      },
      { "id": "paint-stroke", "description": "Informational only: draw with gd_ui_touch after selecting the brush" }
    ]
  }
}
```

`id` matches `^[a-z0-9_.-]{1,64}$`. The bridge reports declarations via `GET /mods` and the MCP tools `gd_mods` /
`gd_capabilities` (each capability has `executable`). Integration states: `available`, `none`, `incompatible`
(other `protocol`), `unavailable` (disabled / not loaded), `invalid`.

## Actions (implemented)

A capability with an `action` can be run with `POST /capabilities/call` / `gd_call_capability`
(`{"mod", "capability", "input"}`). Without an `action` it is informational and the call answers HTTP 501.

| `action.type` | Fields | What the bridge does | `input` |
| --- | --- | --- | --- |
| `ui_activate` | `node`: node ID, must start with the declaring mod's id + `/` | clicks that button or toggle (same as `POST /ui/activate`) | `{"state": bool}` for togglers (optional) |
| `setting` | `key`: one of the declaring mod's own settings | sets it (same as `POST /mods/settings`) | `{"value": ...}` |

A capability can only act on **its own mod's** nodes and settings. Actions do not run arbitrary code in the other
mod; anything beyond clicks, settings and pointer input (`gd_ui_touch`) is out of scope for protocol 1.
No Geode event or exported-function transport is used, because none has been verified against Geode 6.0.0.

## Tests
`cd mcp && npm test` covers: capabilities found, executable flag, mod without interface, incompatible protocol,
disabled mod, absent mod, malformed declaration, and the offline messages for the new routes.
The C++ side (`src/Interop.cpp`) is not covered by automated tests: it needs the game.
