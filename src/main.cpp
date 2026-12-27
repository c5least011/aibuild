#include <Geode/Geode.hpp>
#include <Geode/modify/EditorPauseLayer.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/base64.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/MDTextArea.hpp>
#include <ctime>
#include "core.hpp"

using namespace geode::prelude;

struct $modify(edl, LevelEditorLayer) {
    struct Fields { std::vector<Ref<GameObject>> ai; };
};

static async::TaskHolder<web::WebResponse> task;
static bool busy = false;

struct sel {
    std::vector<GameObject*> objs;
    float x = 1e9f, y = 1e9f, x2 = -1e9f, y2 = -1e9f;
};

static std::string chatlog, lastout, lastkey;
static MDTextArea* chatview = nullptr;

// tin moi nhat nam tren cung
static void post(std::string const& who, std::string const& s) {
    chatlog = "**" + who + ":** " + s + "\n\n" + chatlog;
    if (chatlog.size() > 4000) chatlog.resize(std::min(chatlog.rfind("\n\n", 3800), size_t(3800)));
    if (chatview) chatview->setString(chatlog.c_str());
}
static void say(std::string const& s) {
    Notification::create(s)->show();
    post("Mod", s);
}

static sel pick(LevelEditorLayer* l) {
    sel r;
    auto a = l->m_editorUI->getSelectedObjects();
    if (!a) return r;
    for (auto o : CCArrayExt<GameObject*>(a)) {
        auto m = core::parse(std::string(o->getSaveString(l)));
        float x = core::num(m, 2), y = core::num(m, 3);
        r.x = std::min(r.x, x); r.y = std::min(r.y, y);
        r.x2 = std::max(r.x2, x); r.y2 = std::max(r.y2, y);
        r.objs.push_back(o);
    }
    return r;
}

static std::string dump(LevelEditorLayer* l, GameObject* o, float ox, float oy) {
    auto m = core::parse(std::string(o->getSaveString(l)));
    return core::row({o->m_objectID, core::num(m, 2) - ox, core::num(m, 3) - oy,
        core::num(m, 6), core::num(m, 32, 1), (int)core::num(m, 21), (int)core::num(m, 25)});
}

static bool isdeco(GameObject* o) { return o->m_objectType == GameObjectType::Decoration; }

static std::string examples(std::string const& prompt, float w, float h) {
    auto dir = Mod::get()->getConfigDir() / "lib";
    auto files = file::readDirectory(dir);
    if (files.isErr()) return "";
    std::vector<std::pair<float, std::string>> v;
    for (auto& f : files.unwrap()) {
        auto s = file::readString(f);
        if (s.isOk()) v.push_back({core::score(s.unwrap(), prompt, w, h), s.unwrap()});
    }
    std::sort(v.rbegin(), v.rend());
    std::string out;
    for (size_t i = 0; i < v.size() && i < 2; i++) {
        auto lines = core::split(v[i].second, '\n');
        out += "\nEXAMPLE (L=layout row, D=deco row):\n";
        for (size_t k = 0; k < lines.size() && k < 160; k++) out += lines[k] + "\n";
    }
    return out;
}

static void savesample(LevelEditorLayer* l, std::string const& tag) {
    auto s = pick(l);
    if (s.objs.empty()) return say("Chon object truoc");
    std::string lay, deco;
    for (auto o : s.objs) {
        auto r = dump(l, o, s.x, s.y) + "\n";
        if (isdeco(o)) deco += "D," + r; else lay += "L," + r;
    }
    if (deco.empty()) return say("Vung chon khong co deco");
    auto dir = Mod::get()->getConfigDir() / "lib";
    (void)file::createDirectoryAll(dir);
    auto path = dir / fmt::format("{}.txt", std::time(nullptr));
    auto ok = file::writeString(path, fmt::format("{}\n{} {}\n{}{}", tag, s.x2 - s.x, s.y2 - s.y, lay, deco));
    say(ok.isOk() ? "Da luu mau" : "Luu loi");
}

static void removeai(LevelEditorLayer*, bool quiet = false);

static void generate(LevelEditorLayer* l, std::string const& prompt) {
    if (busy) return say("Dang tao, doi chut");
    auto mod = Mod::get();
    auto key = mod->getSettingValue<std::string>("key");
    auto url = mod->getSettingValue<std::string>("url");
    auto model = mod->getSettingValue<std::string>("model");
    if (key.empty() || model.empty()) return say("Nhap key va model trong settings");
    auto s = pick(l);
    if (s.objs.empty() || s.objs.size() > 600) return say("Chon 1-600 object");
    float w = s.x2 - s.x, h = s.y2 - s.y, ox = s.x, oy = s.y;
    size_t max = mod->getSettingValue<int64_t>("max");

    std::string text = fmt::format(
        "Decorate this Geometry Dash layout. Area {}x{} units, 30 units = 1 block.\n"
        "Reply ONLY with CSV lines: id,x,y,rot,scale,colorChannel,zOrder\n"
        "Decoration object ids only, no triggers, no solids. At most {} lines. Do not hide hazards or the player path.\n"
        "Style: {}\nLAYOUT:\n", w, h, max, prompt);
    for (auto o : s.objs) text += dump(l, o, ox, oy) + "\n";
    text += examples(prompt, w, h);
    text += "You may add ONE line starting with # as a short note to the user.\n";
    auto area = fmt::format("{} {} {} {}", ox, oy, w, h);
    if (area != lastkey) lastout.clear();
    lastkey = area;
    if (!lastout.empty()) text += "Your previous deco is below. Apply the Style request as a change and return the FULL new list:\n" + lastout;

    matjson::Value content = text;
    auto ref = mod->getSettingValue<asp::fs::Path>("ref");
    if (!ref.empty()) {
        auto bin = file::readBinary(ref);
        if (bin.isErr() || bin.unwrap().size() > 4000000) return say("Anh inspire loi hoac > 4MB");
        auto ext = utils::string::toLower(std::string(ref.extension().value_or("")));
        auto mime = ext == "png" ? "image/png" : "image/jpeg";
        auto b64 = utils::base64::encode(bin.unwrap(), utils::base64::Base64Variant::Normal);
        content = matjson::Value::array();
        content.push(matjson::makeObject({{"type", "text"}, {"text", text + "\nUse the image as inspiration, stay original."}}));
        content.push(matjson::makeObject({{"type", "image_url"},
            {"image_url", matjson::makeObject({{"url", fmt::format("data:{};base64,{}", mime, b64)}})}}));
    }
    auto msgs = matjson::Value::array();
    msgs.push(matjson::makeObject({{"role", "user"}, {"content", content}}));
    auto req = web::WebRequest();
    req.header("Authorization", "Bearer " + key);
    req.timeout(asp::Duration::fromSecs(180));
    req.bodyJSON(matjson::makeObject({{"model", model}, {"messages", msgs}}));

    busy = true;
    post("Ban", prompt);
    say("AI dang deco...");
    task.spawn(req.post(url), [w, h, ox, oy, max, ref = WeakRef<LevelEditorLayer>(l)](web::WebResponse res) {
        busy = false;
        auto l = ref.lock();
        if (!l || LevelEditorLayer::get() != l.data()) return;
        if (!res.ok()) return say(fmt::format("API loi {} {}", res.code(), res.errorMessage()));
        auto j = res.json();
        if (j.isErr()) return say("API tra ve khong phai JSON");
        auto txt = j.unwrap()["choices"][0]["message"]["content"].asString();
        if (txt.isErr()) return say("Khong co noi dung tra ve");
        auto items = core::read(txt.unwrap(), w, h, max);
        for (auto& line : core::split(txt.unwrap(), '\n'))
            if (line.starts_with("#")) { post("AI", line.substr(1)); break; }
        if (items.empty()) return say("AI tra sai dinh dang");
        removeai(l.data(), true);
        lastout.clear();
        for (auto& i : items) lastout += core::row(i) + "\n";
        auto made = l->createObjectsFromString(core::build(items, ox, oy), true, true);
        if (!made) return say("Khong tao duoc object");
        auto f = static_cast<edl*>(l.data())->m_fields.self();
        f->ai.clear();
        int n = 0;
        std::vector<GameObject*> bad;
        for (auto o : CCArrayExt<GameObject*>(made)) {
            if (isdeco(o)) { f->ai.push_back(o); n++; } else bad.push_back(o);
        }
        for (auto o : bad) l->removeObject(o, true);
        say(fmt::format("Them {} deco, bo {}", n, bad.size()));
    });
}

static void removeai(LevelEditorLayer* l, bool quiet) {
    auto f = static_cast<edl*>(l)->m_fields.self();
    auto chosen = l->m_editorUI->getSelectedObjects();
    for (auto& o : f->ai)
        if (chosen && chosen->containsObject(o.data())) { l->m_editorUI->deselectAll(); break; }
    auto all = l->getAllObjects();
    for (auto& o : f->ai)
        if (all->containsObject(o.data())) l->removeObject(o.data(), true);
    f->ai.clear();
    if (quiet) return;
    lastout.clear();
    say("Da xoa deco AI");
}

// chi xoa ban trung y het, khong dung trigger/portal/orb
static void optimize(LevelEditorLayer* l) {
    auto s = pick(l);
    std::set<std::string> seen;
    std::vector<GameObject*> dup;
    for (auto o : s.objs) {
        auto t = o->m_objectType;
        if (t != GameObjectType::Decoration && t != GameObjectType::Solid && t != GameObjectType::Hazard) continue;
        if (!seen.insert(std::string(o->getSaveString(l))).second) dup.push_back(o);
    }
    l->m_editorUI->deselectAll();
    for (auto o : dup) l->removeObject(o, false);
    say(fmt::format("Xoa {} object trung", dup.size()));
}

// editor layer: 1 block, 2 hazard, 3 deco
static void restructure(LevelEditorLayer* l) {
    int n = 0;
    for (auto o : pick(l).objs) {
        auto t = o->m_objectType;
        short to = t == GameObjectType::Solid || t == GameObjectType::Slope ? 1
            : t == GameObjectType::Hazard || t == GameObjectType::AnimatedHazard ? 2
            : t == GameObjectType::Decoration ? 3 : 0;
        if (to) { o->m_editorLayer = to; n++; }
    }
    say(fmt::format("Da xep {} object vao layer 1/2/3", n));
}

class aipop : public Popup {
    Ref<LevelEditorLayer> l;
    CCNode* chat = nullptr;
    CCNode* cfg = nullptr;
    TextInput* in = nullptr;
    std::vector<TextInput*> f;

    static void btn(CCNode* page, char const* name, CCPoint pos, std::function<void()> fn) {
        auto spr = ButtonSprite::create(name);
        spr->setScale(.5f);
        auto menu = CCMenu::create();
        menu->setPosition(pos);
        menu->addChild(CCMenuItemExt::createSpriteExtra(spr, [fn](auto) { fn(); }));
        page->addChild(menu);
    }
    static TextInput* field(CCNode* page, char const* hint, float y, float w, std::string const& val) {
        auto t = TextInput::create(w, hint);
        t->setCommonFilter(CommonFilter::Any);
        t->setMaxCharCount(400);
        t->setString(val);
        t->setScale(.8f);
        t->setPosition({190, y});
        page->addChild(t);
        return t;
    }
    void tab(bool settings) {
        // an xa khoi man hinh de khong nhan cham
        chat->setVisible(!settings);
        cfg->setVisible(settings);
        chat->setPositionX(settings ? 5000.f : 0.f);
        cfg->setPositionX(settings ? 0.f : 5000.f);
    }
    void send() {
        auto s = std::string(in->getString());
        if (s.empty()) return say("Nhap yeu cau truoc");
        generate(l, s);
        if (busy) in->setString("");
    }
    void save() {
        auto mod = Mod::get();
        mod->setSettingValue<std::string>("url", std::string(f[0]->getString()));
        mod->setSettingValue<std::string>("key", std::string(f[1]->getString()));
        mod->setSettingValue<std::string>("model", std::string(f[2]->getString()));
        int64_t n = std::strtol(std::string(f[3]->getString()).c_str(), nullptr, 10);
        mod->setSettingValue<int64_t>("max", std::clamp<int64_t>(n, 10, 2000));
        mod->setSettingValue<asp::fs::Path>("ref", asp::fs::Path(std::string(f[4]->getString())));
        say("Da luu settings");
        tab(false);
    }
    bool init(LevelEditorLayer* lel) {
        if (!Popup::init(420.f, 270.f)) return false;
        l = lel;
        setTitle("AI Deco");
        chat = CCNode::create();
        cfg = CCNode::create();
        m_mainLayer->addChild(chat);
        m_mainLayer->addChild(cfg);
        btn(m_mainLayer, "Chat", {55, 248}, [this] { tab(false); });
        btn(m_mainLayer, "Setting", {350, 248}, [this] { tab(true); });

        chatview = MDTextArea::create(chatlog.empty() ? "Chon layout roi nhan yeu cau." : chatlog, {390.f, 130.f});
        chatview->setPosition({210, 165});
        chat->addChild(chatview);
        in = TextInput::create(320.f, "Nhap yeu cau...");
        in->setCommonFilter(CommonFilter::Any);
        in->setMaxCharCount(300);
        in->setPosition({180, 78});
        chat->addChild(in);
        btn(chat, "Gui", {375, 78}, [this] { send(); });
        btn(chat, "Xoa AI", {55, 40}, [this] { removeai(l); });
        btn(chat, "Luu mau", {130, 40}, [this] { savesample(l, std::string(in->getString())); });
        btn(chat, "Optimize", {220, 40}, [this] { optimize(l); });
        btn(chat, "Restructure", {330, 40}, [this] { restructure(l); });

        auto mod = Mod::get();
        std::string vals[] = {
            mod->getSettingValue<std::string>("url"),
            mod->getSettingValue<std::string>("key"),
            mod->getSettingValue<std::string>("model"),
            fmt::format("{}", mod->getSettingValue<int64_t>("max")),
            std::string(mod->getSettingValue<asp::fs::Path>("ref").string())
        };
        char const* hints[] = {"API URL", "API key", "Model", "Max object", "Duong dan anh inspire"};
        for (int i = 0; i < 5; i++) {
            float y = 205.f - i * 34;
            f.push_back(field(cfg, hints[i], y, 380.f, vals[i]));
            btn(cfg, "Dan", {385, y}, [this, i] { f[i]->setString(utils::clipboard::read()); });
        }
        f[1]->setPasswordMode(true);
        btn(cfg, "Luu", {210, 28}, [this] { save(); });
        tab(false);
        return true;
    }
    ~aipop() { chatview = nullptr; }
public:
    static aipop* create(LevelEditorLayer* l) {
        auto p = new aipop();
        if (p->init(l)) { p->autorelease(); return p; }
        delete p;
        return nullptr;
    }
};

struct $modify(pause, EditorPauseLayer) {
    bool init(LevelEditorLayer* l) {
        if (!EditorPauseLayer::init(l)) return false;
        auto menu = CCMenu::create();
        menu->setPosition({CCDirector::get()->getWinSize().width / 2, 25.f});
        menu->addChild(CCMenuItemExt::createSpriteExtra(ButtonSprite::create("AI"),
            [l](auto) { aipop::create(l)->show(); }));
        addChild(menu, 100);
        return true;
    }
};
