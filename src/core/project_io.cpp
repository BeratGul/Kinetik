#include "core/project_io.h"

#include <json.hpp>
#include <filesystem>
#include <fstream>

namespace kinetik {

namespace {

using json = nlohmann::json;

json KeyframeToJson(const Keyframe& k) {
    return json{
        { "t", k.time },
        { "v", k.value },
        { "interp", static_cast<int>(k.interp) },
        { "inInf", k.inInfluence },
        { "inVel", k.inVelocity },
        { "outInf", k.outInfluence },
        { "outVel", k.outVelocity },
    };
}

Keyframe KeyframeFromJson(const json& j) {
    Keyframe k;
    k.time = j.value("t", TickTime{ 0 });
    k.value = j.value("v", 0.0);
    k.interp = static_cast<InterpType>(j.value("interp", 0));
    k.inInfluence = j.value("inInf", 0.33);
    k.inVelocity = j.value("inVel", 0.0);
    k.outInfluence = j.value("outInf", 0.33);
    k.outVelocity = j.value("outVel", 0.0);
    return k;
}

json ParamToJson(const KeyframedParam& p) {
    json keys = json::array();
    for (const auto& k : p.keys) keys.push_back(KeyframeToJson(k));
    return json{
        { "def", p.defaultValue },
        { "anim", p.animated },
        { "keys", keys },
    };
}

KeyframedParam ParamFromJson(const json& j, double fallback) {
    KeyframedParam p(fallback);
    if (!j.is_object()) return p;
    p.defaultValue = j.value("def", fallback);
    p.animated = j.value("anim", false);
    if (j.contains("keys") && j["keys"].is_array()) {
        for (const auto& kj : j["keys"]) p.keys.push_back(KeyframeFromJson(kj));
        p.Sort();
    }
    return p;
}

json ClipToJson(const Clip& c) {
    return json{
        { "id", c.id },
        { "assetId", c.assetId },
        { "linkedClipId", c.linkedClipId },
        { "linkGroupId", c.linkGroupId },
        { "audioStreamIndex", c.audioStreamIndex },
        { "name", c.name },
        { "start", c.timelineStart },
        { "dur", c.duration },
        { "srcIn", c.sourceIn },
        { "disabled", c.disabled },
        { "reverseSpeed", c.reverseSpeed },
        { "color", c.color },
        { "blendMode", static_cast<int>(c.blendMode) },
        { "overlayMode", static_cast<int>(c.overlayMode) },
        { "transform", {
            { "posX", ParamToJson(c.transform.posX) },
            { "posY", ParamToJson(c.transform.posY) },
            { "scaleX", ParamToJson(c.transform.scaleX) },
            { "scaleY", ParamToJson(c.transform.scaleY) },
            { "uniform", c.transform.uniformScale },
            { "rot", ParamToJson(c.transform.rotation) },
            { "anchorX", ParamToJson(c.transform.anchorX) },
            { "anchorY", ParamToJson(c.transform.anchorY) },
            { "opacity", ParamToJson(c.transform.opacity) },
            { "shutter", c.transform.shutterAngle },
            { "trEnabled", c.transform.timeRemapEnabled },
            { "speedPct", ParamToJson(c.transform.speedPercent) },
        }},
        { "colorGrade", {
            { "enabled", c.colorGrade.enabled },
            { "exposure", ParamToJson(c.colorGrade.exposure) },
            { "contrast", ParamToJson(c.colorGrade.contrast) },
            { "saturation", ParamToJson(c.colorGrade.saturation) },
            { "temperature", ParamToJson(c.colorGrade.temperature) },
            { "tint", ParamToJson(c.colorGrade.tint) },
            { "highlights", ParamToJson(c.colorGrade.highlights) },
            { "shadows", ParamToJson(c.colorGrade.shadows) },
        }},
        { "blur", {
            { "enabled", c.blur.enabled },
            { "radius", ParamToJson(c.blur.radius) },
        }},
        { "crop", {
            { "enabled", c.crop.enabled },
            { "left", ParamToJson(c.crop.left) },
            { "right", ParamToJson(c.crop.right) },
            { "top", ParamToJson(c.crop.top) },
            { "bottom", ParamToJson(c.crop.bottom) },
        }},
        { "text", {
            { "enabled", c.text.enabled },
            { "text", c.text.text },
            { "fontFamily", c.text.fontFamily },
            { "fontSize", c.text.fontSize },
            { "bold", c.text.bold },
            { "italic", c.text.italic },
            { "alignment", c.text.alignment },
            { "color", { c.text.color[0], c.text.color[1], c.text.color[2], c.text.color[3] } },
            { "strokeEnabled", c.text.strokeEnabled },
            { "strokeWidth", c.text.strokeWidth },
            { "strokeColor", { c.text.strokeColor[0], c.text.strokeColor[1], c.text.strokeColor[2], c.text.strokeColor[3] } },
            { "shadowEnabled", c.text.shadowEnabled },
            { "shadowOffsetX", c.text.shadowOffsetX },
            { "shadowOffsetY", c.text.shadowOffsetY },
            { "shadowColor", { c.text.shadowColor[0], c.text.shadowColor[1], c.text.shadowColor[2], c.text.shadowColor[3] } },
            { "bgEnabled", c.text.bgEnabled },
            { "bgPadding", c.text.bgPadding },
            { "bgColor", { c.text.bgColor[0], c.text.bgColor[1], c.text.bgColor[2], c.text.bgColor[3] } },
            { "lineSpacing", c.text.lineSpacing },
        }},
        { "audio", {
            { "volDb", ParamToJson(c.audio.volumeDb) },
            { "clipGainDb", c.audio.clipGainDb },
            { "pan", ParamToJson(c.audio.pan) },
            { "muted", c.audio.muted },
            { "trEnabled", c.audio.timeRemapEnabled },
            { "maintainPitch", c.audio.maintainPitch },
            { "speedPct", ParamToJson(c.audio.speedPercent) },
            { "lpEnabled", c.audio.lowpassEnabled },
            { "lpCutoff", ParamToJson(c.audio.lowpassCutoffHz) },
            { "hpEnabled", c.audio.highpassEnabled },
            { "hpCutoff", ParamToJson(c.audio.highpassCutoffHz) },
            { "fadeIn", c.audio.fadeInTicks },
            { "fadeOut", c.audio.fadeOutTicks },
            { "constPowFade", c.audio.constantPowerFade },
        }},
    };
}

Clip ClipFromJson(const json& j) {
    Clip c;
    c.id = j.value("id", EntityId{ 0 });
    c.assetId = j.value("assetId", EntityId{ 0 });
    c.linkedClipId = j.value("linkedClipId", EntityId{ 0 });
    c.linkGroupId = j.value("linkGroupId", EntityId{ 0 });
    c.audioStreamIndex = j.value("audioStreamIndex", 0);
    c.name = j.value("name", "");
    c.timelineStart = j.value("start", TickTime{ 0 });
    c.duration = j.value("dur", TickTime{ 0 });
    c.sourceIn = j.value("srcIn", TickTime{ 0 });
    c.disabled = j.value("disabled", false);
    c.reverseSpeed = j.value("reverseSpeed", false);
    c.color = j.value("color", 0xFFB8855Cu);
    c.blendMode = static_cast<BlendMode>(j.value("blendMode", 0));
    c.overlayMode = static_cast<ClipOverlayMode>(j.value("overlayMode", static_cast<int>(ClipOverlayMode::Opacity)));
    if (j.contains("transform") && j["transform"].is_object()) {
        const auto& t = j["transform"];
        c.transform.posX = ParamFromJson(t.value("posX", json::object()), 0.5);
        c.transform.posY = ParamFromJson(t.value("posY", json::object()), 0.5);
        c.transform.scaleX = ParamFromJson(t.value("scaleX", json::object()), 100.0);
        c.transform.scaleY = ParamFromJson(t.value("scaleY", json::object()), 100.0);
        c.transform.uniformScale = t.value("uniform", true);
        c.transform.rotation = ParamFromJson(t.value("rot", json::object()), 0.0);
        c.transform.anchorX = ParamFromJson(t.value("anchorX", json::object()), 0.5);
        c.transform.anchorY = ParamFromJson(t.value("anchorY", json::object()), 0.5);
        c.transform.opacity = ParamFromJson(t.value("opacity", json::object()), 100.0);
        c.transform.shutterAngle = t.value("shutter", 0.0);
        c.transform.timeRemapEnabled = t.value("trEnabled", false);
        c.transform.speedPercent = ParamFromJson(t.value("speedPct", json::object()), 100.0);
    }
    if (j.contains("colorGrade") && j["colorGrade"].is_object()) {
        const auto& cg = j["colorGrade"];
        c.colorGrade.enabled = cg.value("enabled", false);
        c.colorGrade.exposure = ParamFromJson(cg.value("exposure", json::object()), 0.0);
        c.colorGrade.contrast = ParamFromJson(cg.value("contrast", json::object()), 0.0);
        c.colorGrade.saturation = ParamFromJson(cg.value("saturation", json::object()), 100.0);
        c.colorGrade.temperature = ParamFromJson(cg.value("temperature", json::object()), 0.0);
        c.colorGrade.tint = ParamFromJson(cg.value("tint", json::object()), 0.0);
        c.colorGrade.highlights = ParamFromJson(cg.value("highlights", json::object()), 0.0);
        c.colorGrade.shadows = ParamFromJson(cg.value("shadows", json::object()), 0.0);
    }
    if (j.contains("blur") && j["blur"].is_object()) {
        const auto& b = j["blur"];
        c.blur.enabled = b.value("enabled", false);
        c.blur.radius = ParamFromJson(b.value("radius", json::object()), 0.0);
    }
    if (j.contains("crop") && j["crop"].is_object()) {
        const auto& cr = j["crop"];
        c.crop.enabled = cr.value("enabled", false);
        c.crop.left = ParamFromJson(cr.value("left", json::object()), 0.0);
        c.crop.right = ParamFromJson(cr.value("right", json::object()), 0.0);
        c.crop.top = ParamFromJson(cr.value("top", json::object()), 0.0);
        c.crop.bottom = ParamFromJson(cr.value("bottom", json::object()), 0.0);
    }
    if (j.contains("text") && j["text"].is_object()) {
        const auto& tx = j["text"];
        auto readCol = [](const json& obj, const char* key, float dst[4]) {
            if (!obj.contains(key) || !obj[key].is_array() || obj[key].size() < 4) return;
            for (size_t i = 0; i < 4; ++i) dst[i] = obj[key][i].get<float>();
        };
        c.text.enabled = tx.value("enabled", false);
        c.text.text = tx.value("text", std::string("New Text"));
        c.text.fontFamily = tx.value("fontFamily", std::string("Segoe UI"));
        c.text.fontSize = tx.value("fontSize", 72.0f);
        c.text.bold = tx.value("bold", true);
        c.text.italic = tx.value("italic", false);
        c.text.alignment = tx.value("alignment", 1);
        readCol(tx, "color", c.text.color);
        c.text.strokeEnabled = tx.value("strokeEnabled", false);
        c.text.strokeWidth = tx.value("strokeWidth", 4.0f);
        readCol(tx, "strokeColor", c.text.strokeColor);
        c.text.shadowEnabled = tx.value("shadowEnabled", true);
        c.text.shadowOffsetX = tx.value("shadowOffsetX", 3.0f);
        c.text.shadowOffsetY = tx.value("shadowOffsetY", 3.0f);
        readCol(tx, "shadowColor", c.text.shadowColor);
        c.text.bgEnabled = tx.value("bgEnabled", false);
        c.text.bgPadding = tx.value("bgPadding", 18.0f);
        readCol(tx, "bgColor", c.text.bgColor);
        c.text.lineSpacing = tx.value("lineSpacing", 1.15f);
    }
    if (j.contains("audio") && j["audio"].is_object()) {
        const auto& a = j["audio"];
        c.audio.volumeDb = ParamFromJson(a.value("volDb", json::object()), 0.0);
        c.audio.clipGainDb = a.value("clipGainDb", 0.0);
        c.audio.pan = ParamFromJson(a.value("pan", json::object()), 0.0);
        c.audio.muted = a.value("muted", false);
        c.audio.timeRemapEnabled = a.value("trEnabled", false);
        c.audio.maintainPitch = a.value("maintainPitch", false);
        c.audio.speedPercent = ParamFromJson(a.value("speedPct", json::object()), 100.0);
        c.audio.lowpassEnabled = a.value("lpEnabled", false);
        c.audio.lowpassCutoffHz = ParamFromJson(a.value("lpCutoff", json::object()), 20000.0);
        c.audio.highpassEnabled = a.value("hpEnabled", false);
        c.audio.highpassCutoffHz = ParamFromJson(a.value("hpCutoff", json::object()), 20.0);
        c.audio.fadeInTicks = a.value("fadeIn", TickTime{ 0 });
        c.audio.fadeOutTicks = a.value("fadeOut", TickTime{ 0 });
        c.audio.constantPowerFade = a.value("constPowFade", true);
    }
    return c;
}

json TrackToJson(const Track& tr) {
    json clips = json::array();
    for (const auto& c : tr.clips) clips.push_back(ClipToJson(c));
    return json{
        { "id", tr.id },
        { "type", static_cast<int>(tr.type) },
        { "name", tr.name },
        { "displayName", tr.displayName },
        { "muted", tr.muted },
        { "solo", tr.solo },
        { "locked", tr.locked },
        { "visible", tr.visible },
        { "sourcePatch", tr.sourcePatch },
        { "targeted", tr.targeted },
        { "heightPx", tr.heightPx },
        { "clips", clips },
    };
}

Track TrackFromJson(const json& j) {
    Track tr;
    tr.id = j.value("id", EntityId{ 0 });
    tr.type = static_cast<TrackType>(j.value("type", 0));
    tr.name = j.value("name", "");
    tr.displayName = j.value("displayName", tr.type == TrackType::Video ? "Video" : "Audio");
    tr.muted = j.value("muted", false);
    tr.solo = j.value("solo", false);
    tr.locked = j.value("locked", false);
    tr.visible = j.value("visible", true);
    tr.sourcePatch = j.value("sourcePatch", false);
    tr.targeted = j.value("targeted", true);
    tr.heightPx = j.value("heightPx", tr.type == TrackType::Video ? 54.0f : 56.0f);
    if (j.contains("clips") && j["clips"].is_array()) {
        for (const auto& cj : j["clips"]) tr.clips.push_back(ClipFromJson(cj));
        tr.SortClips();
    }
    return tr;
}

} // namespace

bool SaveProject(const Project& project, const std::string& path, std::string* outError) {
    try {
        json bins = json::array();
        for (const auto& b : project.bins) {
            bins.push_back({ { "id", b.id }, { "parent", b.parentBinId }, { "name", b.name }, { "expanded", b.expanded } });
        }
        json assets = json::array();
        for (const auto& a : project.assets) {
            assets.push_back({
                { "id", a.id },
                { "binId", a.binId },
                { "name", a.name },
                { "path", a.path },
                { "hasVideo", a.hasVideo },
                { "hasAudio", a.hasAudio },
                { "isStill", a.isStill },
                { "width", a.width },
                { "height", a.height },
                { "fpsNum", a.fps.num },
                { "fpsDen", a.fps.den },
                { "sampleRate", a.sampleRate },
                { "channels", a.channels },
                { "audioStreamCount", a.audioStreamCount },
                { "duration", a.duration },
                { "color", a.labelColor },
            });
        }
        json markers = json::array();
        for (const auto& m : project.sequence.markers) {
            markers.push_back({ { "id", m.id }, { "tick", m.tick }, { "name", m.name }, { "color", m.color } });
        }
        json vTracks = json::array();
        for (const auto& t : project.sequence.videoTracks) vTracks.push_back(TrackToJson(t));
        json aTracks = json::array();
        for (const auto& t : project.sequence.audioTracks) aTracks.push_back(TrackToJson(t));

        json root = {
            { "version", 2 },
            { "name", project.name },
            { "nextId", project.nextId },
            { "bins", bins },
            { "assets", assets },
            { "sequence", {
                { "name", project.sequence.name },
                { "width", project.sequence.width },
                { "height", project.sequence.height },
                { "fpsNum", project.sequence.fps.num },
                { "fpsDen", project.sequence.fps.den },
                { "sampleRate", project.sequence.sampleRate },
                { "inPoint", project.sequence.inPoint },
                { "outPoint", project.sequence.outPoint },
                { "markers", markers },
                { "videoTracks", vTracks },
                { "audioTracks", aTracks },
            }},
        };

        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            if (outError) *outError = "Failed to open file for writing: " + path;
            return false;
        }
        ofs << root.dump(2);
        return ofs.good();
    } catch (const std::exception& ex) {
        if (outError) *outError = ex.what();
        return false;
    }
}

bool LoadProject(const std::string& path, Project* outProject, std::string* outError) {
    if (!outProject) return false;
    try {
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs) {
            if (outError) *outError = "Failed to open project: " + path;
            return false;
        }
        json root = json::parse(ifs);
        Project p;
        p.bins.clear();
        p.assets.clear();
        p.sequence.videoTracks.clear();
        p.sequence.audioTracks.clear();

        p.name = root.value("name", "Untitled");
        p.filePath = path;
        p.nextId = root.value("nextId", EntityId{ 1 });

        if (root.contains("bins") && root["bins"].is_array()) {
            for (const auto& bj : root["bins"]) {
                Bin b;
                b.id = bj.value("id", EntityId{ 0 });
                b.parentBinId = bj.value("parent", EntityId{ 0 });
                b.name = bj.value("name", "Bin");
                b.expanded = bj.value("expanded", true);
                p.bins.push_back(std::move(b));
            }
        }
        if (root.contains("assets") && root["assets"].is_array()) {
            for (const auto& aj : root["assets"]) {
                MediaAsset a;
                a.id = aj.value("id", EntityId{ 0 });
                a.binId = aj.value("binId", EntityId{ 0 });
                a.name = aj.value("name", "");
                a.path = aj.value("path", "");
                if (!a.path.empty()) {
                    const std::filesystem::path ap(a.path);
                    if (ap.is_relative() && !std::filesystem::exists(ap)) {
                        const std::filesystem::path projDir = std::filesystem::path(path).parent_path();
                        const std::filesystem::path c1 = projDir / ap;
                        const std::filesystem::path c2 = projDir.parent_path() / ap;
                        if (std::filesystem::exists(c1)) a.path = std::filesystem::weakly_canonical(c1).string();
                        else if (std::filesystem::exists(c2)) a.path = std::filesystem::weakly_canonical(c2).string();
                    }
                }
                a.hasVideo = aj.value("hasVideo", false);
                a.hasAudio = aj.value("hasAudio", false);
                a.isStill = aj.value("isStill", false);
                a.width = aj.value("width", 0);
                a.height = aj.value("height", 0);
                a.fps = { aj.value("fpsNum", 30), aj.value("fpsDen", 1) };
                a.sampleRate = aj.value("sampleRate", 0);
                a.channels = aj.value("channels", 0);
                a.audioStreamCount = aj.value("audioStreamCount", a.hasAudio ? 1 : 0);
                a.duration = aj.value("duration", TickTime{ 0 });
                a.labelColor = aj.value("color", 0xFFB8855Cu);
                p.assets.push_back(std::move(a));
            }
        }
        if (root.contains("sequence") && root["sequence"].is_object()) {
            const auto& sj = root["sequence"];
            p.sequence.name = sj.value("name", "Main");
            p.sequence.width = sj.value("width", 1920);
            p.sequence.height = sj.value("height", 1080);
            p.sequence.fps = { sj.value("fpsNum", 30), sj.value("fpsDen", 1) };
            p.sequence.sampleRate = sj.value("sampleRate", 48000);
            p.sequence.inPoint = sj.value("inPoint", TickTime{ -1 });
            p.sequence.outPoint = sj.value("outPoint", TickTime{ -1 });
            if (sj.contains("markers") && sj["markers"].is_array()) {
                for (const auto& mj : sj["markers"]) {
                    TimelineMarker m;
                    m.id = mj.value("id", EntityId{ 0 });
                    m.tick = mj.value("tick", TickTime{ 0 });
                    m.name = mj.value("name", "Marker");
                    m.color = mj.value("color", 0xFF6CD64Eu);
                    p.sequence.markers.push_back(std::move(m));
                }
            }
            if (sj.contains("videoTracks") && sj["videoTracks"].is_array()) {
                for (const auto& tj : sj["videoTracks"]) p.sequence.videoTracks.push_back(TrackFromJson(tj));
            }
            if (sj.contains("audioTracks") && sj["audioTracks"].is_array()) {
                for (const auto& tj : sj["audioTracks"]) p.sequence.audioTracks.push_back(TrackFromJson(tj));
            }
        }
        if (p.sequence.videoTracks.empty()) {
            Track v1; v1.id = p.AllocId(); v1.type = TrackType::Video; v1.name = "V1"; v1.sourcePatch = true; v1.targeted = true;
            p.sequence.videoTracks.push_back(v1);
        }
        if (p.sequence.audioTracks.empty()) {
            Track a1; a1.id = p.AllocId(); a1.type = TrackType::Audio; a1.name = "A1"; a1.sourcePatch = true; a1.targeted = true;
            p.sequence.audioTracks.push_back(a1);
        }
        *outProject = std::move(p);
        return true;
    } catch (const std::exception& ex) {
        if (outError) *outError = ex.what();
        return false;
    }
}

} // namespace kinetik
