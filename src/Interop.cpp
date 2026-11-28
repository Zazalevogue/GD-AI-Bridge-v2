// Interop with other Geode mods. Everything here works on mods that were never written for
// GD AI Bridge, using only public Geode / cocos2d APIs:
//   1. discovery   GET  /mods, GET /mods/settings   (id, version, settings, nodes they put in the UI)
//   2. settings    POST /mods/settings              (change another mod's setting like the user would)
//   3. editor UI   GET  /ui, POST /ui/activate, POST /ui/touch
//                  (find buttons/tabs added by a mod, click them, tap or drag on screen or in the level)
//   4. declared    POST /capabilities/call          (mod.json "data"."gd-ai-bridge" capabilities with an "action")
// Every handler runs on the main thread (see Server.cpp). Actions need the setting "allow-mod-control".
// NOTE: written without access to the Geode 6.0.0 SDK headers: compile and test it (see README).
#include "Api.hpp"

#include <Geode/Geode.hpp>
#include <Geode/loader/SettingV3.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>

using namespace geode::prelude;

namespace {
    // The editor layer puts the ground at y = 90, level data at y = 0 (same as Api.cpp).
    constexpr float GROUND_OFFSET = 90.f;

    // GET params arrive as strings, POST bodies as numbers; accept both.
    double num(matjson::Value const& input, std::string_view key, double fallback) {
        if (!input.contains(key)) return fallback;
        auto const& v = input[key];
        if (v.isNumber()) return v.asDouble().unwrapOr(fallback);
        if (v.isString()) return numFromString<double>(v.asString().unwrap()).unwrapOr(fallback);
        return fallback;
    }

    bool flag(matjson::Value const& input, std::string_view key) {
        if (!input.contains(key)) return false;
        auto const& v = input[key];
        if (v.isString()) return v.asString().unwrap() == "1" || v.asString().unwrap() == "true";
        return v.asBool().unwrapOr(false);
    }

    std::string text(matjson::Value const& input, std::string_view key) {
        if (!input.contains(key)) return "";
        auto const& v = input[key];
        if (v.isString()) return v.asString().unwrapOr("");
        if (v.isNumber()) return fmt::format("{}", v.asDouble().unwrapOr(0));
        return "";
    }

    std::string lower(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    // Reading (discovery) is always allowed. Acting on other mods can be switched off in the mod settings.
    bool interopAllowed() {
        return Mod::get()->getSettingValue<bool>("allow-mod-control");
    }

    ApiResult denied() {
        return ApiResult::error(403, "Controlling other mods is switched off: enable \"Allow controlling other mods\" in the GD AI Bridge settings.");
    }

    // ---------------------------------------------------------------- editor UI

    CCNode* uiRoot() {
        return CCDirector::get()->getRunningScene();
    }

    // Visit nodes depth-first. `visit` returns false to stop the whole walk. `budget` caps visited nodes.
    using Visit = std::function<bool(CCNode*, std::string const&, bool, int)>;

    bool walk(CCNode* node, std::string const& path, bool visible, int depth, int maxDepth, size_t& budget, Visit const& visit) {
        if (budget == 0) return false;
        budget--;
        if (!visit(node, path, visible, depth)) return false;
        if (depth >= maxDepth) return true;
        auto children = node->getChildren();
        if (!children) return true;
        for (unsigned i = 0; i < children->count(); i++) {
            auto child = typeinfo_cast<CCNode*>(children->objectAtIndex(i));
            if (!child) continue;
            auto childPath = path.empty() ? std::to_string(i) : path + "/" + std::to_string(i);
            if (!walk(child, childPath, visible && child->isVisible(), depth + 1, maxDepth, budget, visit)) return false;
        }
        return true;
    }

    char const* kindOf(CCNode* node) {
        if (typeinfo_cast<CCMenuItemToggler*>(node)) return "toggler";
        if (typeinfo_cast<CCMenuItem*>(node)) return "button";
        if (typeinfo_cast<CCLabelBMFont*>(node) || typeinfo_cast<CCLabelTTF*>(node)) return "label";
        if (typeinfo_cast<CCMenu*>(node)) return "menu";
        if (typeinfo_cast<CCLayer*>(node)) return "layer";
        if (typeinfo_cast<CCSprite*>(node)) return "sprite";
        return "node";
    }

    // Geode node IDs made with "name"_spr look like "mod.id/name": the part before '/' is the owning mod.
    std::string ownerOf(std::string const& id) {
        auto slash = id.find('/');
        if (slash == std::string::npos || slash == 0) return "";
        auto prefix = id.substr(0, slash);
        return Loader::get()->getLoadedMod(prefix) ? prefix : "";
    }

    // First label text found in the subtree (buttons usually hold their text in a child label).
    std::string firstLabel(CCNode* node, int& budget) {
        if (budget-- <= 0) return "";
        if (auto l = typeinfo_cast<CCLabelBMFont*>(node)) return l->getString();
        if (auto l = typeinfo_cast<CCLabelTTF*>(node)) return l->getString();
        auto children = node->getChildren();
        if (!children) return "";
        for (unsigned i = 0; i < children->count(); i++) {
            if (auto child = typeinfo_cast<CCNode*>(children->objectAtIndex(i))) {
                auto t = firstLabel(child, budget);
                if (!t.empty()) return t;
            }
        }
        return "";
    }

    std::string textOf(CCNode* node) {
        int budget = 40;
        return firstLabel(node, budget);
    }

    // Center of a node in screen points (origin bottom-left, y up): the space /ui/touch uses by default.
    CCPoint centerOf(CCNode* node) {
        auto size = node->getContentSize();
        return node->convertToWorldSpace(CCPoint(size.width / 2, size.height / 2));
    }

    matjson::Value nodeJson(CCNode* node, std::string const& path, bool visible) {
        auto id = std::string(node->getID());
        auto size = node->getContentSize();
        auto center = centerOf(node);
        auto json = matjson::makeObject({
            {"path", path},
            {"kind", kindOf(node)},
            {"visible", visible},
            {"x", std::round(center.x)},
            {"y", std::round(center.y)},
            {"width", std::round(size.width)},
            {"height", std::round(size.height)},
            {"children", static_cast<int>(node->getChildrenCount())},
        });
        if (!id.empty()) {
            json["id"] = id;
            auto owner = ownerOf(id);
            if (!owner.empty()) json["mod"] = owner;
        }
        if (auto item = typeinfo_cast<CCMenuItem*>(node)) {
            json["enabled"] = item->isEnabled();
            if (auto toggler = typeinfo_cast<CCMenuItemToggler*>(node)) json["toggled"] = toggler->isToggled();
            auto t = textOf(node);
            if (!t.empty()) json["text"] = t;
        } else if (auto l = typeinfo_cast<CCLabelBMFont*>(node)) {
            json["text"] = std::string(l->getString());
        } else if (auto l = typeinfo_cast<CCLabelTTF*>(node)) {
            json["text"] = std::string(l->getString());
        }
        return json;
    }

    // How many nodes of the current scene belong to each mod (by node ID prefix).
    std::unordered_map<std::string, int> ownerCounts() {
        std::unordered_map<std::string, int> counts;
        auto root = uiRoot();
        if (!root) return counts;
        size_t budget = 200000;
        walk(root, "", true, 0, 40, budget, [&](CCNode* n, std::string const&, bool, int) {
            auto id = std::string(n->getID());
            auto slash = id.find('/');
            if (slash != std::string::npos && slash > 0) counts[id.substr(0, slash)]++;
            return true;
        });
        return counts;
    }

    struct Found {
        CCNode* node = nullptr;
        std::string path;
        bool visible = false;
    };

    // A node is addressed by "path" (child indexes from the scene, as returned by GET /ui, e.g. "3/0/2")
    // or by "id" (+ optional "index" among the matches; hidden nodes only with include_hidden).
    std::optional<Found> resolveNode(matjson::Value const& input, std::string& err) {
        auto root = uiRoot();
        if (!root) {
            err = "No scene is running";
            return std::nullopt;
        }
        if (input.contains("path")) {
            auto path = text(input, "path");
            CCNode* node = root;
            bool visible = root->isVisible();
            std::string current;
            if (!path.empty()) {
                for (auto const& part : string::split(path, "/")) {
                    auto idx = numFromString<int>(part);
                    auto children = node->getChildren();
                    if (!idx || !children || *idx < 0 || *idx >= static_cast<int>(children->count())) {
                        err = fmt::format("No node at path \"{}\" (the UI changed? list it again with GET /ui)", path);
                        return std::nullopt;
                    }
                    node = typeinfo_cast<CCNode*>(children->objectAtIndex(*idx));
                    if (!node) {
                        err = fmt::format("No node at path \"{}\"", path);
                        return std::nullopt;
                    }
                    visible = visible && node->isVisible();
                    current += (current.empty() ? "" : "/") + part;
                }
            }
            return Found{node, current, visible};
        }

        auto id = text(input, "id");
        if (id.empty()) {
            err = "Send {\"id\": \"mod.id/node\"} or {\"path\": \"3/0/2\"} (both come from GET /ui)";
            return std::nullopt;
        }
        auto wanted = static_cast<int>(num(input, "index", 0));
        bool hidden = flag(input, "include_hidden");
        int seen = 0;
        std::optional<Found> found;
        size_t budget = 200000;
        walk(root, "", root->isVisible(), 0, 40, budget, [&](CCNode* n, std::string const& p, bool vis, int) {
            if (std::string(n->getID()) != id) return true;
            if (!vis && !hidden) return true;
            if (seen++ == wanted) {
                found = Found{n, p, vis};
                return false;
            }
            return true;
        });
        if (!found) err = fmt::format("No {}node with id \"{}\"{} in the current scene", hidden ? "" : "visible ", id, wanted ? fmt::format(" at index {}", wanted) : "");
        return found;
    }

    // ---------------------------------------------------------------- mods

    matjson::Value settingsJson(Mod* mod) {
        auto list = matjson::Value::array();
        auto const& raw = mod->getMetadata().getRawJSON();
        for (auto const& key : mod->getSettingKeys()) {
            auto entry = matjson::makeObject({{"key", key}});
            // The declaration from mod.json: type, default, min/max, allowed values...
            if (raw.contains("settings") && raw["settings"].isObject() && raw["settings"].contains(key)) {
                entry["definition"] = raw["settings"][key];
            }
            try {
                if (auto setting = mod->getSetting(key)) {
                    matjson::Value value;
                    if (setting->save(value)) entry["value"] = value;
                }
            } catch (std::exception const&) {
                // custom settings of a mod that is not loaded: report the definition only
            }
            list.push(entry);
        }
        return list;
    }

    matjson::Value modEntry(Mod* mod, std::unordered_map<std::string, int> const& counts) {
        std::string id(mod->getID());
        auto developers = matjson::Value::array();
        for (auto const& d : mod->getDevelopers()) developers.push(d);
        auto entry = matjson::makeObject({
            {"id", id},
            {"name", std::string(mod->getName())},
            {"version", mod->getVersion().toVString()},
            {"enabled", mod->isOrWillBeEnabled()},
            {"loaded", mod->isLoaded()},
            {"developers", developers},
            {"settings", static_cast<int>(mod->getSettingKeys().size())},
        });
        if (auto description = mod->getDescription()) entry["description"] = *description;
        auto it = counts.find(id);
        entry["ui_nodes"] = it == counts.end() ? 0 : it->second;
        auto const& raw = mod->getMetadata().getRawJSON();
        if (raw.contains("data") && raw["data"].isObject() && raw["data"].contains("gd-ai-bridge")) {
            entry["bridge"] = raw["data"]["gd-ai-bridge"];
        }
        return entry;
    }

    // Small helper so a Geode API difference in the generic fallback only breaks one place.
    bool loadSettingJson(Mod* mod, std::string const& key, matjson::Value const& value) {
        auto setting = mod->getSetting(key);
        return setting && setting->load(value);
    }

    // ---------------------------------------------------------------- simulated touches

    // cocos2d touch types (CCTOUCHBEGAN, ...), written out so no extra header is needed.
    constexpr unsigned TOUCH_BEGAN = 0, TOUCH_MOVED = 1, TOUCH_ENDED = 2;

    struct TouchJob {
        bool active = false;
        bool finished = false;
        std::vector<CCPoint> points; // screen points, origin bottom-left
        size_t next = 0;
        size_t perFrame = 1;
        int phase = 0; // 0: began pending, 1: moving, 2: ended pending
        size_t events = 0;
        Ref<CCTouch> touch;
    };

    TouchJob g_touch;

    void sendTouch(unsigned type, CCPoint point) {
        // CCTouch wants UI coordinates (origin top-left); the dispatcher converts them back to GL.
        auto height = CCDirector::get()->getWinSize().height;
        g_touch.touch->setTouchInfo(0, point.x, height - point.y);
        auto set = CCSet::create();
        set->addObject(g_touch.touch);
        CCDirector::get()->getTouchDispatcher()->touches(set, nullptr, type);
        g_touch.events++;
    }

    // One step per frame: began, then the moves (perFrame points at a time), then ended.
    void touchStep() {
        if (!g_touch.active) return;
        if (g_touch.phase == 0) {
            sendTouch(TOUCH_BEGAN, g_touch.points[0]);
            g_touch.next = 1;
            g_touch.phase = 1;
        } else if (g_touch.phase == 1) {
            for (size_t n = 0; n < g_touch.perFrame && g_touch.next < g_touch.points.size(); n++, g_touch.next++) {
                sendTouch(TOUCH_MOVED, g_touch.points[g_touch.next]);
            }
            if (g_touch.next >= g_touch.points.size()) g_touch.phase = 2;
        } else {
            sendTouch(TOUCH_ENDED, g_touch.points.back());
            g_touch.active = false;
            g_touch.finished = true;
            g_touch.touch = nullptr;
            return;
        }
        queueInMainThread([] { touchStep(); });
    }
}

// --------------------------------------------------------------------- endpoints

ApiResult modsList(matjson::Value const&) {
    auto counts = ownerCounts();
    auto list = matjson::Value::array();
    for (auto mod : Loader::get()->getAllMods()) {
        if (mod == Mod::get()) continue;
        list.push(modEntry(mod, counts));
    }
    return ApiResult::ok(matjson::makeObject({
        {"protocol", 1},
        {"interop_enabled", interopAllowed()},
        {"mods", list},
    }));
}

ApiResult modSettingsGet(matjson::Value const& input) {
    auto id = text(input, "mod");
    if (id.empty()) return ApiResult::error(400, "Send ?mod=<mod id> (ids come from GET /mods)");
    auto mod = Loader::get()->getInstalledMod(id);
    if (!mod) return ApiResult::error(404, fmt::format("Mod \"{}\" is not installed", id));
    return ApiResult::ok(matjson::makeObject({{"mod", id}, {"settings", settingsJson(mod)}}));
}

ApiResult modSettingsSet(matjson::Value const& input) {
    if (!interopAllowed()) return denied();
    auto id = text(input, "mod"), key = text(input, "key");
    if (id.empty() || key.empty() || !input.contains("value")) {
        return ApiResult::error(400, "Send {\"mod\": \"mod.id\", \"key\": \"setting-key\", \"value\": ...}");
    }
    auto mod = Loader::get()->getInstalledMod(id);
    if (!mod) return ApiResult::error(404, fmt::format("Mod \"{}\" is not installed", id));
    if (mod == Mod::get()) return ApiResult::error(403, "GD AI Bridge does not change its own settings");
    if (!mod->isLoaded()) return ApiResult::error(409, fmt::format("Mod \"{}\" is not loaded (disabled or failed to load)", id));
    if (!mod->hasSetting(key)) return ApiResult::error(404, fmt::format("Mod \"{}\" has no setting \"{}\" (see GET /mods/settings)", id, key));

    auto const& value = input["value"];
    auto const& raw = mod->getMetadata().getRawJSON();
    std::string type;
    if (raw.contains("settings") && raw["settings"].isObject() && raw["settings"].contains(key) &&
        raw["settings"][key].isObject() && raw["settings"][key].contains("type")) {
        type = raw["settings"][key]["type"].asString().unwrapOr("");
    }
    if (flag(input, "dry_run")) {
        return ApiResult::ok(matjson::makeObject({{"dry_run", true}, {"would_set", key}, {"type", type}}));
    }

    try {
        // Typed setters go through Geode's normal path, so the mod's own change listeners run.
        if (type == "bool" && value.isBool()) {
            mod->setSettingValue<bool>(key, value.asBool().unwrap());
        } else if (type == "int" && value.isNumber()) {
            mod->setSettingValue<int64_t>(key, static_cast<int64_t>(value.asDouble().unwrap()));
        } else if (type == "float" && value.isNumber()) {
            mod->setSettingValue<double>(key, value.asDouble().unwrap());
        } else if (type == "string" && value.isString()) {
            mod->setSettingValue<std::string>(key, value.asString().unwrap());
        } else if (!loadSettingJson(mod, key, value)) {
            return ApiResult::error(400, fmt::format("Could not set \"{}\": the value does not fit the setting type \"{}\"", key, type));
        }
    } catch (std::exception const& e) {
        return ApiResult::error(500, fmt::format("Could not set \"{}\": {}", key, e.what()));
    }

    matjson::Value now;
    if (auto setting = mod->getSetting(key)) setting->save(now);
    return ApiResult::ok(matjson::makeObject({{"mod", id}, {"key", key}, {"value", now}}));
}

ApiResult uiList(matjson::Value const& input) {
    auto root = uiRoot();
    if (!root) return ApiResult::error(409, "No scene is running");

    // Optional sub-tree to start from (a path returned by an earlier call).
    CCNode* start = root;
    std::string startPath;
    bool startVisible = root->isVisible();
    if (input.contains("root") && !text(input, "root").empty()) {
        std::string err;
        auto found = resolveNode(matjson::makeObject({{"path", text(input, "root")}}), err);
        if (!found) return ApiResult::error(404, err);
        start = found->node;
        startPath = found->path;
        startVisible = found->visible;
    }

    int maxDepth = std::clamp(static_cast<int>(num(input, "depth", 6)), 0, 30);
    size_t limit = static_cast<size_t>(std::clamp(num(input, "limit", 200), 1.0, 1000.0));
    size_t offset = static_cast<size_t>(std::max(0.0, num(input, "offset", 0)));
    auto modFilter = text(input, "mod");
    auto contains = lower(text(input, "contains"));
    auto kindFilter = text(input, "kind");
    bool interactive = flag(input, "interactive");
    bool hidden = flag(input, "include_hidden");

    auto list = matjson::Value::array();
    size_t matched = 0, listed = 0;
    size_t budget = 100000;
    walk(start, startPath, startVisible, 0, maxDepth, budget, [&](CCNode* n, std::string const& path, bool visible, int) {
        if (!visible && !hidden) return true;
        auto id = std::string(n->getID());
        if (!modFilter.empty()) {
            if (ownerOf(id) != modFilter && id.rfind(modFilter + "/", 0) != 0) return true;
        }
        if (!kindFilter.empty() && kindFilter != kindOf(n)) return true;
        if (interactive && !typeinfo_cast<CCMenuItem*>(n)) return true;
        if (!contains.empty()) {
            auto label = lower(textOf(n));
            if (lower(id).find(contains) == std::string::npos && label.find(contains) == std::string::npos) return true;
        }
        if (matched++ < offset || listed >= limit) return true;
        listed++;
        list.push(nodeJson(n, path, visible));
        return true;
    });

    auto result = matjson::makeObject({
        {"total", matched},
        {"returned", listed},
        {"coordinates", "x,y = node center in screen points (origin bottom-left, y up): the default space of POST /ui/touch. "
                        "path = child indexes from the scene, valid until the UI changes."},
        {"nodes", list},
    });
    if (matched > offset + listed) {
        result["hint"] = "More matches than returned: narrow with mod, contains, kind, interactive=1, root, depth, or page with offset.";
    }
    return ApiResult::ok(result);
}

ApiResult uiActivate(matjson::Value const& input) {
    if (!interopAllowed()) return denied();
    std::string err;
    auto found = resolveNode(input, err);
    if (!found) return ApiResult::error(404, err);

    auto item = typeinfo_cast<CCMenuItem*>(found->node);
    if (!item) {
        return ApiResult::error(400, "That node is not a button. Look for kind \"button\"/\"toggler\" (GET /ui?interactive=1), or tap its position with POST /ui/touch.");
    }
    if (!found->visible && !flag(input, "force")) {
        return ApiResult::error(409, "That button is hidden (its tab or panel is closed?). Open the tab first, or pass {\"force\": true}.");
    }
    if (!item->isEnabled()) return ApiResult::error(409, "That button is disabled");

    // A toggler can be asked for a state: nothing happens if it is already there.
    if (auto toggler = typeinfo_cast<CCMenuItemToggler*>(item); toggler && input.contains("state")) {
        if (toggler->isToggled() == flag(input, "state")) {
            return ApiResult::ok(matjson::makeObject({{"activated", false}, {"already", true}, {"path", found->path}}));
        }
    }
    if (flag(input, "dry_run")) {
        return ApiResult::ok(matjson::makeObject({{"dry_run", true}, {"would_activate", found->path}, {"text", textOf(item)}}));
    }

    // Same call the menu makes when the user releases a tap on the button.
    item->activate();
    auto result = matjson::makeObject({{"activated", true}, {"path", found->path}});
    auto id = std::string(item->getID());
    if (!id.empty()) result["id"] = id;
    return ApiResult::ok(result);
}

// Starts a tap / drag; Server.cpp then polls touchPoll() until it has ended (like /test).
ApiResult touchStart(matjson::Value const& input) {
    if (!interopAllowed()) return denied();
    if (g_touch.active) return ApiResult::error(409, "A touch sequence is already running");

    auto space = text(input, "space");
    if (space.empty()) space = "screen";
    if (space != "screen" && space != "level") return ApiResult::error(400, "space must be \"screen\" or \"level\"");

    // "level": level coordinates (as /objects), converted with the editor's object layer so zoom and scroll count.
    auto toScreen = [&](double x, double y) -> std::optional<CCPoint> {
        if (space == "screen") return CCPoint(static_cast<float>(x), static_cast<float>(y));
        auto lel = LevelEditorLayer::get();
        if (!lel || !lel->m_objectLayer) return std::nullopt;
        return lel->m_objectLayer->convertToWorldSpace(CCPoint(static_cast<float>(x), static_cast<float>(y) + GROUND_OFFSET));
    };

    std::vector<CCPoint> points;
    if (input.contains("points") && input["points"].isArray()) {
        for (auto const& p : input["points"]) {
            auto point = toScreen(num(p, "x", 0), num(p, "y", 0));
            if (!point) return ApiResult::error(409, "Not in the level editor, so level coordinates cannot be converted");
            points.push_back(*point);
        }
    } else if (input.contains("id") || input.contains("path")) {
        std::string err;
        auto found = resolveNode(input, err);
        if (!found) return ApiResult::error(404, err);
        points.push_back(centerOf(found->node));
    } else if (input.contains("x") && input.contains("y")) {
        auto point = toScreen(num(input, "x", 0), num(input, "y", 0));
        if (!point) return ApiResult::error(409, "Not in the level editor, so level coordinates cannot be converted");
        points.push_back(*point);
    } else {
        return ApiResult::error(400, "Send {\"x\", \"y\"} for a tap, {\"points\": [{\"x\",\"y\"}, ...]} for a drag, or {\"id\" | \"path\"} to tap a node. Optional: \"space\": \"screen\" (default) | \"level\", \"per_frame\".");
    }
    if (points.empty()) return ApiResult::error(400, "No points given");
    if (points.size() > 5000) return ApiResult::error(400, "Too many points (max 5000)");
    if (flag(input, "dry_run")) {
        return ApiResult::ok(matjson::makeObject({{"dry_run", true}, {"would_touch_points", points.size()}}));
    }

    auto touch = new CCTouch();
    touch->autorelease();
    g_touch = TouchJob{};
    g_touch.points = std::move(points);
    g_touch.perFrame = static_cast<size_t>(std::clamp(num(input, "per_frame", 1), 1.0, 200.0));
    g_touch.touch = touch;
    g_touch.active = true;
    queueInMainThread([] { touchStep(); });
    return ApiResult::ok(matjson::makeObject({{"started", true}, {"points", g_touch.points.size()}}));
}

std::optional<ApiResult> touchPoll() {
    if (g_touch.active) return std::nullopt;
    if (!g_touch.finished) return ApiResult::error(409, "No touch sequence has been started");
    return ApiResult::ok(matjson::makeObject({
        {"done", true},
        {"points", g_touch.points.size()},
        {"events_sent", g_touch.events},
    }));
}

// Capabilities a mod declares in mod.json ("data"."gd-ai-bridge"."capabilities"[]) can carry an "action":
//   {"type": "ui_activate", "node": "<its own mod id>/<node id>"}   -> click that button (input: {"state": bool} for togglers)
//   {"type": "setting", "key": "<one of its own settings>"}          -> set it to input.value
// Actions are limited to the declaring mod's own nodes and settings.
ApiResult callCapability(matjson::Value const& input) {
    if (!interopAllowed()) return denied();
    auto modId = text(input, "mod"), capId = text(input, "capability");
    if (modId.empty() || capId.empty()) {
        return ApiResult::error(400, "Send {\"mod\": \"mod.id\", \"capability\": \"id\", \"input\": {...}}");
    }
    auto mod = Loader::get()->getInstalledMod(modId);
    if (!mod) return ApiResult::error(404, fmt::format("Mod \"{}\" is not installed", modId));
    if (!mod->isLoaded() || !mod->isOrWillBeEnabled()) return ApiResult::error(409, fmt::format("Mod \"{}\" is not loaded", modId));

    auto const& raw = mod->getMetadata().getRawJSON();
    if (!(raw.contains("data") && raw["data"].isObject() && raw["data"].contains("gd-ai-bridge") && raw["data"]["gd-ai-bridge"].isObject())) {
        return ApiResult::error(404, fmt::format("Mod \"{}\" declares no gd-ai-bridge capabilities (you can still use GET /ui and GET /mods/settings on it)", modId));
    }
    auto const& decl = raw["data"]["gd-ai-bridge"];
    if (!decl.contains("protocol") || decl["protocol"].asInt().unwrapOr(0) != 1) {
        return ApiResult::error(409, "Unsupported gd-ai-bridge protocol version (this bridge speaks protocol 1)");
    }
    if (!decl.contains("capabilities") || !decl["capabilities"].isArray()) {
        return ApiResult::error(404, "That mod declares no capabilities");
    }
    matjson::Value const* cap = nullptr;
    for (auto const& c : decl["capabilities"]) {
        if (c.isObject() && c.contains("id") && c["id"].asString().unwrapOr("") == capId) {
            cap = &c;
            break;
        }
    }
    if (!cap) return ApiResult::error(404, fmt::format("Mod \"{}\" does not announce capability \"{}\"", modId, capId));
    if (!cap->contains("action") || !(*cap)["action"].isObject()) {
        return ApiResult::error(501, "This capability is announced but has no executable \"action\" in the mod's mod.json, so the bridge cannot run it.");
    }

    auto const& action = (*cap)["action"];
    auto type = text(action, "type");
    auto in = input.contains("input") && input["input"].isObject() ? input["input"] : matjson::Value::object();

    if (type == "ui_activate") {
        auto node = text(action, "node");
        if (node.rfind(modId + "/", 0) != 0) {
            return ApiResult::error(403, "A capability may only act on nodes whose id starts with its own mod id");
        }
        auto sub = matjson::makeObject({{"id", node}});
        if (in.contains("state")) sub["state"] = in["state"];
        if (flag(input, "dry_run")) sub["dry_run"] = true;
        return uiActivate(sub);
    }
    if (type == "setting") {
        auto key = text(action, "key");
        if (!in.contains("value")) return ApiResult::error(400, "Send {\"input\": {\"value\": ...}} for a setting capability");
        auto sub = matjson::makeObject({{"mod", modId}, {"key", key}, {"value", in["value"]}});
        if (flag(input, "dry_run")) sub["dry_run"] = true;
        return modSettingsSet(sub);
    }
    return ApiResult::error(400, fmt::format("Unsupported action type \"{}\" (supported: ui_activate, setting)", type));
}
