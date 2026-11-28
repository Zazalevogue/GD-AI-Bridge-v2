#!/usr/bin/env node
// MCP adapter for the GD AI Bridge mod: exposes the mod's local HTTP API as MCP tools.
import { McpServer } from "@modelcontextprotocol/sdk/server/mcp.js";
import { StdioServerTransport } from "@modelcontextprotocol/sdk/server/stdio.js";
import { z } from "zod";
import * as offline from "./offline.js";
import { evaluateMods, findCapability } from "./extensions.js";

const BASE = process.env.GD_BRIDGE_URL ?? "http://127.0.0.1:7312";

// Live: talk to the mod. If the game is closed, edit the save file instead (offline mode).
async function call(method, path, body) {
  let res;
  try {
    res = await fetch(BASE + path, {
      method,
      headers: body ? { "Content-Type": "application/json" } : {},
      body: body ? JSON.stringify(body) : undefined,
    });
  } catch {
    if (offline.isGameRunning()) {
      throw new Error(`Geometry Dash is running but the mod doesn't answer at ${BASE}. Is GD AI Bridge installed and enabled?`);
    }
    return offline.request(method, path, body ?? {});
  }
  const data = await res.json();
  if (!res.ok) throw new Error(data.error ?? `HTTP ${res.status}`);
  return data;
}

// Level management only makes sense offline; live, the open level is whatever the editor shows.
async function callOffline(method, path, body) {
  const live = await fetch(BASE + "/status").then(() => true, () => false);
  if (live) throw new Error("The game is running. Open the level in the editor yourself, or close the game to manage levels offline.");
  if (offline.isGameRunning()) throw new Error("Geometry Dash is running. Close it completely to manage levels offline.");
  return offline.request(method, path, body ?? {});
}

function query(params) {
  const entries = Object.entries(params).filter(([, v]) => v !== undefined);
  return entries.length ? "?" + new URLSearchParams(entries.map(([k, v]) => [k, String(v)])) : "";
}

const result = (data) => ({ content: [{ type: "text", text: JSON.stringify(data) }] });

const server = new McpServer({ name: "gd-ai-bridge", version: "0.4.0" });

function tool(name, description, inputSchema, run) {
  server.registerTool(name, { description, inputSchema }, async (args) => {
    try {
      return result(await run(args));
    } catch (e) {
      return { content: [{ type: "text", text: e.message }], isError: true };
    }
  });
}

const objectSchema = z.object({
  id: z.number().int().describe("GD object ID, e.g. 1 = default block, 8 = spike. See gd_reference for more"),
  x: z.number().describe("X position. 1 block = 30 units; grid cell centers are 15, 45, 75..."),
  y: z.number().describe("Y position, same units as x; 15 = first row above the ground"),
  rotation: z.number().optional().describe("Degrees, clockwise"),
  scale: z.number().optional(),
  scale_x: z.number().optional(),
  scale_y: z.number().optional(),
  flip_x: z.boolean().optional(),
  flip_y: z.boolean().optional(),
  groups: z.array(z.number().int()).optional().describe("Group IDs (for triggers)"),
  props: z
    .record(z.string(), z.union([z.string(), z.number()]))
    .optional()
    .describe("Any other raw GD object property by key, e.g. {\"21\": 3} = main color channel 3"),
});

// Same fields minus the position, for tools that place many copies of one object.
const templateFields = objectSchema.omit({ x: true, y: true }).shape;

// Which objects a tool acts on: explicit uids, or everything inside an area.
const targetFields = {
  uids: z.array(z.number().int()).optional(),
  region: z
    .object({
      x_min: z.number().optional(),
      x_max: z.number().optional(),
      y_min: z.number().optional(),
      y_max: z.number().optional(),
    })
    .optional()
    .describe("Alternative to uids: all objects inside this area"),
};

// Safety fields shared by every tool that changes the level.
const safetyFields = {
  dry_run: z.boolean().optional().describe("Preview only: report what would change and change nothing"),
  confirm: z.boolean().optional().describe("Required to delete/update more than 500 objects or over half of the level"),
};

tool(
  "gd_status",
  "Check the connection: live (editor open: level name, object count, playtest state) or offline (game closed: " +
    "editing the save file directly; playtests and selection need the game).",
  {},
  () => call("GET", "/status"),
);

tool(
  "gd_reference",
  "Coordinate system, common object IDs (blocks, spikes, pads, orbs, portals, triggers) and measured jump physics " +
    "(heights and lengths per speed, pads, orbs, ship). Call once before building.",
  {},
  async () => {
    const info = await call("GET", "/");
    // Offline there is no mod to ask, so fall back to the copy shipped with the adapter.
    const { units, common_object_ids, physics } = info.offline ? offline.REFERENCE : info;
    return { units, common_object_ids, physics };
  },
);

tool(
  "gd_list_levels",
  "List your local (created) levels and which one offline mode is working on. Offline only (game closed).",
  {},
  () => callOffline("GET", "/levels"),
);

tool(
  "gd_open_level",
  "Choose which local level to edit while the game is closed (by name). Offline only; live, the level open in " +
    "the editor is used. Without this, offline mode uses your most recently created level.",
  { name: z.string() },
  (a) => callOffline("POST", "/levels/open", a),
);

tool(
  "gd_export_level",
  "Save the level open in offline mode as a .gdlvl file (default: on the Desktop), which the user can import " +
    "in Geometry Dash 2.209+ even while the game is running. Offline only (game closed).",
  {
    path: z.string().optional().describe("Full file path ending in .gdlvl; default: Desktop/<level name>.gdlvl"),
    overwrite: z.boolean().optional().describe("Replace an existing file (refused by default)"),
  },
  (a) => callOffline("POST", "/levels/export", a),
);

tool(
  "gd_create_level",
  "Create a new empty local level and open it for editing. Offline only (game closed); it shows up at the top " +
    "of your Created levels next time you start the game.",
  { name: z.string() },
  (a) => callOffline("POST", "/levels/create", a),
);

tool(
  "gd_get_objects",
  "List objects in the open level, optionally only within an x range. Compact by default: " +
    "'uid,id,x,y[,rotation,scale_x,scale_y];...' (rotation/scale only when not default).",
  {
    x_min: z.number().optional(),
    x_max: z.number().optional(),
    offset: z.number().int().optional(),
    limit: z.number().int().optional().describe("Default 1000"),
    json: z.boolean().optional().describe("Full JSON per object instead of the compact format"),
    raw: z.boolean().optional().describe("JSON only: also return each object's raw GD save string"),
  },
  ({ json, raw, ...a }) =>
    call("GET", "/objects" + query({ ...a, raw: raw ? 1 : undefined, format: json || raw ? undefined : "compact" })),
);

tool(
  "gd_map",
  "ASCII map of a level area, one character per block (# block, ^ hazard, o orb, _ pad, P portal...). " +
    "The cheapest way to see the layout. Defaults to 60 x 12 blocks from x_min.",
  {
    x_min: z.number().optional(),
    x_max: z.number().optional(),
    y_min: z.number().optional(),
    y_max: z.number().optional(),
  },
  (a) => call("GET", "/map" + query(a)),
);

tool(
  "gd_get_selection",
  "List the objects the user currently has selected in the editor.",
  { raw: z.boolean().optional() },
  (a) => call("GET", "/selection" + query({ raw: a.raw ? 1 : undefined })),
);

tool(
  "gd_get_level_string",
  "Get the full raw level string (all objects and level settings) of the open level.",
  {},
  () => call("GET", "/level-string"),
);

tool(
  "gd_add_objects",
  "Add objects to the open level. All objects are added as a single undo step. Returns the new objects' uids.",
  {
    objects: z.array(objectSchema).optional(),
    raw: z.string().optional().describe("Alternative: raw GD object string, objects separated by ';'"),
    ...safetyFields,
  },
  (a) => call("POST", "/objects", a),
);

tool(
  "gd_fill",
  "Fill a rectangle with one object type (e.g. a wall or floor of blocks) in a single call. " +
    "Corners are object positions, e.g. x1=15,y1=15,x2=285,y2=75 fills 10x3 blocks. Single undo step.",
  {
    ...templateFields,
    x1: z.number(),
    y1: z.number(),
    x2: z.number(),
    y2: z.number(),
    step: z.number().optional().describe("Spacing, default 30 (one block)"),
    step_x: z.number().optional(),
    step_y: z.number().optional(),
    ...safetyFields,
  },
  (a) => call("POST", "/objects/fill", a),
);

tool(
  "gd_line",
  "Place one object type along a line, e.g. a row of spikes or a diagonal of orbs. Single undo step.",
  {
    ...templateFields,
    x1: z.number(),
    y1: z.number(),
    x2: z.number(),
    y2: z.number().optional().describe("Defaults to y1 (horizontal line)"),
    step: z.number().optional().describe("Spacing, default 30"),
    count: z.number().int().optional().describe("Alternative to step: exactly this many objects, evenly spaced"),
    ...safetyFields,
  },
  (a) => call("POST", "/objects/line", a),
);

tool(
  "gd_copy",
  "Duplicate objects (by uids or region) with an offset; 'times' repeats it, each copy shifted by dx,dy more. " +
    "Great for repeating a pattern. Single undo step.",
  { ...targetFields, dx: z.number(), dy: z.number().optional(), times: z.number().int().optional(), ...safetyFields },
  (a) => call("POST", "/objects/copy", a),
);

tool(
  "gd_move",
  "Move objects (by uids or region) by dx,dy. Keeps their uids. Single undo step.",
  { ...targetFields, dx: z.number(), dy: z.number().optional(), ...safetyFields },
  (a) => call("POST", "/objects/move", a),
);

tool(
  "gd_update",
  "Change properties of existing objects (by uids or region): id, position, rotation, scale, flip, groups, props. " +
    "The objects are replaced, so they get new uids (returned); undoing takes 2 steps.",
  { ...targetFields, set: objectSchema.partial(), ...safetyFields },
  (a) => call("POST", "/objects/update", a),
);

tool(
  "gd_delete_objects",
  "Delete objects by uids or inside a region. Single undo step. Large deletions need confirm=true; use dry_run first.",
  { ...targetFields, ...safetyFields },
  (a) => call("POST", "/objects/delete", a),
);

tool(
  "gd_select",
  "Select objects in the editor by uid so the user can see them. Empty list deselects all.",
  { uids: z.array(z.number().int()) },
  (a) => call("POST", "/select", a),
);

tool("gd_undo", "Undo the last editor action.", {}, () => call("POST", "/undo"));

tool(
  "gd_test",
  "Play the level automatically with a planned list of inputs and get the result: passed/died, where the player " +
    "died, which objects were next to it, progress % and the player's path ('x,y;...'). The game plays the inputs " +
    "itself at exact positions. Use it to check that a section is beatable, then fix the level or the inputs and retry. " +
    "A cube tap while airborne does nothing: read the path to see where the player lands, and press after landing " +
    "(or from the edge of a block).",
  {
    inputs: z
      .array(
        z.object({
          x: z.number().describe("Player x where the button is pressed"),
          release: z.number().optional().describe("Player x where it is released; omit for a short tap (one jump)"),
        }),
      )
      .optional()
      .describe("Button presses in order. Holding works for ship/wave/ufo and repeated cube jumps"),
    until_x: z.number().optional().describe("Counts as passed at this x. Default: just past the last object"),
    speed: z.number().optional().describe("Game speed while testing, 0.25-4 (default 1)"),
    timeout: z.number().optional().describe("Seconds before giving up (default 120)"),
    path_step: z.number().optional().describe("Record the path every N units of x (5-300, default 30)"),
  },
  (a) => call("POST", "/test", a),
);

tool(
  "gd_playtest",
  "Start or stop the editor playtest.",
  { action: z.enum(["start", "stop"]) },
  (a) => call("POST", "/playtest", a),
);


// --- other installed mods (live only: needs the game mod) ---
// Two ways in. Any mod can be inspected and driven through its settings and the buttons it puts in the editor
// (gd_mods -> gd_mod_settings / gd_ui -> gd_set_mod_setting / gd_ui_activate / gd_ui_touch). Mods that declare
// capabilities in mod.json additionally get named, documented actions (gd_capabilities / gd_call_capability).

async function evaluatedMods() {
  const data = await call("GET", "/mods");
  if (data.offline) throw new Error("Mod discovery needs Geometry Dash running with GD AI Bridge loaded.");
  return evaluateMods(data.mods);
}

tool(
  "gd_mods",
  "List the other Geode mods installed in the running game: id, name, version, enabled/loaded, number of settings, " +
    "and 'ui_nodes' = how many nodes of the CURRENT screen the mod added (open the editor, and the mod's editor tab, " +
    "to see them). Every listed mod can be worked with through gd_mod_settings and gd_ui, even if it announces nothing. " +
    "'integration' is 'available' when the mod also declares named capabilities (see gd_capabilities).",
  {},
  async () => ({ protocol: 1, mods: await evaluatedMods() }),
);

tool(
  "gd_mod_settings",
  "Settings of one installed mod: each setting's mod.json definition (type, min/max, allowed values, description) " +
    "and its current value. Use the id from gd_mods.",
  { mod: z.string().describe("Mod id, e.g. 'author.mod-name'") },
  (a) => call("GET", "/mods/settings" + query(a)),
);

tool(
  "gd_set_mod_setting",
  "Change a setting of another mod, exactly as the user would in its settings page (the mod's own listeners run). " +
    "Check the type and limits with gd_mod_settings first. Use dry_run to preview. Refused when the user switched off " +
    "'Allow controlling other mods' in the GD AI Bridge settings.",
  {
    mod: z.string(),
    key: z.string().describe("Setting key from gd_mod_settings"),
    value: z.union([z.boolean(), z.number(), z.string(), z.array(z.any()), z.record(z.string(), z.any())]),
    dry_run: z.boolean().optional(),
  },
  (a) => call("POST", "/mods/settings", a),
);

tool(
  "gd_ui",
  "Inspect the nodes of the current screen: buttons, toggles, labels, menus. Filter with mod=<id> to see what a mod " +
    "added (its editor tab, tool buttons), interactive=true for clickable things only, contains=<text or id part>, " +
    "kind, root=<path> to look inside one node, depth, limit/offset. Each node has a 'path', maybe an 'id', its center " +
    "x/y in screen points, visibility, text and, for buttons, enabled/toggled. Hidden nodes (closed tabs) are skipped " +
    "unless include_hidden=true. The UI changes after every click: list again before the next step.",
  {
    mod: z.string().optional().describe("Only nodes whose id belongs to this mod (id prefix 'mod.id/')"),
    contains: z.string().optional().describe("Substring of the node id or its text, case-insensitive"),
    kind: z.enum(["button", "toggler", "label", "menu", "layer", "sprite", "node"]).optional(),
    interactive: z.boolean().optional(),
    root: z.string().optional().describe("Path of a node from an earlier listing: list only inside it"),
    depth: z.number().int().optional().describe("Default 6, max 30"),
    limit: z.number().int().optional().describe("Default 200, max 1000"),
    offset: z.number().int().optional(),
    include_hidden: z.boolean().optional(),
  },
  ({ interactive, include_hidden, ...a }) =>
    call("GET", "/ui" + query({ ...a, interactive: interactive ? 1 : undefined, include_hidden: include_hidden ? 1 : undefined })),
);

tool(
  "gd_ui_activate",
  "Click a button or toggle found with gd_ui (by 'id' or by 'path'; 'index' picks among nodes sharing an id). " +
    "Works like a user click, so use it to open a mod's editor tab and to pick its tools. For togglers, 'state' " +
    "makes it a no-op when already in that state. Refused for hidden or disabled buttons, and when the user switched " +
    "off 'Allow controlling other mods'.",
  {
    id: z.string().optional(),
    path: z.string().optional(),
    index: z.number().int().optional(),
    state: z.boolean().optional(),
    include_hidden: z.boolean().optional(),
    force: z.boolean().optional().describe("Click even if the button is hidden"),
    dry_run: z.boolean().optional(),
  },
  (a) => call("POST", "/ui/activate", a),
);

tool(
  "gd_ui_touch",
  "Tap or drag like a finger, for tools that need pointer input (brushes, line/curve/polygon tools of other mods). " +
    "Give x,y for a tap, points=[{x,y},...] for a drag/stroke, or id/path to tap a node's center. space='screen' " +
    "(default, the x/y of gd_ui) or 'level' (level coordinates like gd_add_objects; follows the editor's zoom and scroll). " +
    "per_frame = points sent per frame (default 1; raise it for long strokes). Select the tool first with gd_ui_activate, " +
    "then check the result with gd_map / gd_get_objects.",
  {
    x: z.number().optional(),
    y: z.number().optional(),
    points: z.array(z.object({ x: z.number(), y: z.number() })).optional(),
    id: z.string().optional(),
    path: z.string().optional(),
    space: z.enum(["screen", "level"]).optional(),
    per_frame: z.number().int().optional(),
    dry_run: z.boolean().optional(),
  },
  (a) => call("POST", "/ui/touch", a),
);

tool(
  "gd_capabilities",
  "Named capabilities that other mods explicitly announce to GD AI Bridge (only mods whose integration is 'available'). " +
    "'executable' tells whether the bridge can run it through gd_call_capability.",
  {},
  async () => ({
    capabilities: (await evaluatedMods()).filter((m) => m.integration === "available")
      .flatMap((m) => m.capabilities.map((c) => ({ mod: m.id, ...c }))),
  }),
);

tool(
  "gd_call_capability",
  "Run a capability another mod announced (see gd_capabilities). Only announced, executable capabilities of enabled, " +
    "compatible mods are accepted; the action can only touch that mod's own settings and buttons.",
  { mod: z.string(), capability: z.string(), input: z.record(z.string(), z.unknown()).optional(), dry_run: z.boolean().optional() },
  async ({ mod, capability, input, dry_run }) => {
    const found = findCapability(await evaluatedMods(), mod, capability);
    if (found.error) throw new Error(found.error);
    return call("POST", "/capabilities/call", { mod, capability, input: input ?? {}, dry_run });
  },
);

await server.connect(new StdioServerTransport());
