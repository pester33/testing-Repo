#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <ctime>

using namespace geode::prelude;

// ===========================================================================
// Small helpers
// ===========================================================================

static std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string trim(std::string s) {
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
}

static void goTo(CCScene* scene) {
    if (scene) CCDirector::get()->pushScene(CCTransitionFade::create(0.35f, scene));
}

// A GD sprite, trying a few frame names in order
static CCSprite* frameSprite(std::initializer_list<char const*> names) {
    for (auto name : names) {
        if (CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName(name)) return CCSprite::createWithSpriteFrameName(name);
    }
    return nullptr;
}

// ----- Recently opened levels (IDs, newest first) -----

static void rememberLevel(int id) {
    if (id <= 0) return;
    auto ids = Mod::get()->getSavedValue<std::vector<int>>("recent-levels");
    std::erase(ids, id);
    ids.insert(ids.begin(), id);
    if (ids.size() > 12) ids.resize(12);
    Mod::get()->setSavedValue("recent-levels", ids);
}

static std::vector<GJGameLevel*> recentLevels(size_t max) {
    std::vector<GJGameLevel*> out;
    auto glm = GameLevelManager::get();
    for (int id : Mod::get()->getSavedValue<std::vector<int>>("recent-levels")) {
        if (auto lvl = glm->getSavedLevel(id)) out.push_back(lvl);
        if (out.size() >= max) return out;
    }
    // top up with saved levels if you haven't opened many yet
    if (auto saved = glm->getSavedLevels(false, 0)) {
        for (auto lvl : CCArrayExt<GJGameLevel*>(saved)) {
            if (out.size() >= max) break;
            if (std::find(out.begin(), out.end(), lvl) == out.end()) out.push_back(lvl);
        }
    }
    return out;
}

// ----- Recent searches -----

static std::vector<std::string> recentSearches() {
    return Mod::get()->getSavedValue<std::vector<std::string>>("recent-searches");
}

static void rememberSearch(std::string text) {
    text = trim(text);
    if (text.empty()) return;
    auto all = recentSearches();
    std::erase_if(all, [&](std::string const& s) { return lower(s) == lower(text); });
    all.insert(all.begin(), text);
    if (all.size() > 6) all.resize(6);
    Mod::get()->setSavedValue("recent-searches", all);
}

// ----- Difficulty face + colour for a level -----

static int difficultyOf(GJGameLevel* lvl) {
    if (lvl->m_autoLevel) return -1;
    if (lvl->m_demon.value() > 0) {
        switch (lvl->m_demonDifficulty) {
            case 3: return 7;   // easy demon
            case 4: return 8;   // medium
            case 5: return 9;   // insane
            case 6: return 10;  // extreme
            default: return 6;  // hard
        }
    }
    return lvl->getAverageDifficulty();
}

static ccColor3B difficultyColor(int diff) {
    switch (diff) {
        case -1: return { 70, 90, 120 };
        case 1: return { 40, 110, 200 };
        case 2: return { 40, 150, 80 };
        case 3: return { 200, 140, 30 };
        case 4: return { 200, 70, 50 };
        case 5: return { 170, 60, 170 };
        case 0: return { 70, 80, 100 };
        default: return { 140, 30, 40 }; // demons
    }
}

// ===========================================================================
// Shared look
// ===========================================================================

static constexpr ccColor3B TILE = { 38, 56, 104 };
static constexpr ccColor3B TEXT_DIM = { 170, 185, 215 };

static CCScale9Sprite* box(CCSize size, ccColor3B color, GLubyte opacity = 255) {
    auto spr = CCScale9Sprite::create("square02b_001.png");
    spr->setContentSize(size);
    spr->setColor(color);
    spr->setOpacity(opacity);
    return spr;
}

static CCLayerGradient* background() {
    auto win = CCDirector::get()->getWinSize();
    auto bg = CCLayerGradient::create({ 22, 40, 86, 255 }, { 8, 12, 32, 255 });
    bg->setContentSize(win);
    return bg;
}

// ===========================================================================
// Big on-screen keyboard
// ===========================================================================

class HandheldKeyboard : public Popup {
protected:
    static constexpr float W = 470.f;
    static constexpr float H = 285.f;
    static constexpr float KEY_H = 30.f;
    static constexpr float GAP = 4.f;

    struct Key {
        std::string label;
        float width;
        CCScale9Sprite* bg = nullptr;
        CCLabelBMFont* text = nullptr;
    };

    std::vector<std::vector<Key>> m_rows;
    std::string m_text;
    size_t m_maxLen = 0;
    bool m_upper = false;
    int m_row = 1;
    int m_col = 0;
    CCLabelBMFont* m_display = nullptr;
    std::function<void(std::string const&)> m_onDone;

    bool init(std::string const& title, std::string initial, size_t maxLen, std::function<void(std::string const&)> onDone) {
        if (!Popup::init(W, H)) return false;
        this->setTitle(title);
        m_text = std::move(initial);
        m_maxLen = maxLen;
        m_onDone = std::move(onDone);

        auto field = box({ W - 50.f, 34.f }, { 0, 0, 0 }, 110);
        field->setPosition({ W / 2, H - 62.f });
        m_mainLayer->addChild(field);

        m_display = CCLabelBMFont::create("", "bigFont.fnt");
        m_display->setPosition({ W / 2, H - 62.f });
        m_mainLayer->addChild(m_display);

        auto row = [](std::string chars, std::vector<std::string> extra = {}) {
            std::vector<Key> keys;
            for (char c : chars) keys.push_back({ std::string(1, c), 38.f });
            for (auto& e : extra) keys.push_back({ e, 38.f });
            return keys;
        };
        m_rows = {
            row("1234567890"),
            row("qwertyuiop"),
            row("asdfghjkl", { "-" }),
            row("zxcvbnm", { ".", "!", "?" }),
            { { "SHIFT", 70.f }, { "SPACE", 150.f }, { "DEL", 60.f }, { "CLEAR", 64.f }, { "DONE", 80.f } },
        };

        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        m_mainLayer->addChild(menu);

        float y = H - 104.f;
        for (int r = 0; r < static_cast<int>(m_rows.size()); r++) {
            auto& keys = m_rows[r];
            float total = -GAP;
            for (auto& k : keys) total += k.width + GAP;
            float x = W / 2 - total / 2;
            for (int c = 0; c < static_cast<int>(keys.size()); c++) {
                auto& k = keys[c];
                auto node = CCNode::create();
                node->setContentSize({ k.width, KEY_H });
                k.bg = box({ k.width, KEY_H }, TILE);
                k.bg->setPosition({ k.width / 2, KEY_H / 2 });
                node->addChild(k.bg);
                k.text = CCLabelBMFont::create(k.label.c_str(), "bigFont.fnt");
                k.text->limitLabelWidth(k.width - 8.f, k.label.size() == 1 ? 0.55f : 0.42f, 0.1f);
                k.text->setPosition({ k.width / 2, KEY_H / 2 + 1.f });
                node->addChild(k.text);
                auto btn = CCMenuItemExt::createSpriteExtra(node, [this, r, c](CCMenuItemSpriteExtra*) {
                    m_row = r;
                    m_col = c;
                    this->press();
                });
                btn->setPosition({ x + k.width / 2, y });
                menu->addChild(btn);
                x += k.width + GAP;
            }
            y -= KEY_H + GAP;
        }

        auto hint = CCLabelBMFont::create("A: press   X: delete   Y: space   LB: shift   Start: done   B: close", "chatFont.fnt");
        hint->setScale(0.5f);
        hint->setOpacity(170);
        hint->setPosition({ W / 2, 16.f });
        m_mainLayer->addChild(hint);

        this->refresh();
        return true;
    }

    void type(char c) {
        if (m_upper && std::isalpha(static_cast<unsigned char>(c))) c = static_cast<char>(std::toupper(c));
        if (m_maxLen > 0 && m_text.size() >= m_maxLen) return;
        m_text += c;
        this->refresh();
    }

    void finish() {
        auto done = m_onDone;
        auto text = m_text;
        this->onClose(nullptr);
        if (done) done(text);
    }

    void press() {
        auto const& label = m_rows[m_row][m_col].label;
        if (label == "SHIFT") { m_upper = !m_upper; this->refresh(); }
        else if (label == "SPACE") this->type(' ');
        else if (label == "DEL") { if (!m_text.empty()) m_text.pop_back(); this->refresh(); }
        else if (label == "CLEAR") { m_text.clear(); this->refresh(); }
        else if (label == "DONE") this->finish();
        else this->type(label[0]);
    }

    void move(int dr, int dc) {
        int rows = static_cast<int>(m_rows.size());
        if (dr != 0) {
            float frac = (m_col + 0.5f) / m_rows[m_row].size();
            m_row = (m_row + dr + rows) % rows;
            m_col = std::clamp(static_cast<int>(frac * m_rows[m_row].size()), 0, static_cast<int>(m_rows[m_row].size()) - 1);
        }
        if (dc != 0) {
            int cols = static_cast<int>(m_rows[m_row].size());
            m_col = (m_col + dc + cols) % cols;
        }
        this->refresh();
    }

    void refresh() {
        m_display->setString(m_text.empty() ? "Type here..." : (m_text + "_").c_str());
        m_display->setOpacity(m_text.empty() ? 120 : 255);
        m_display->limitLabelWidth(W - 70.f, 0.6f, 0.2f);
        for (int r = 0; r < static_cast<int>(m_rows.size()); r++) {
            for (int c = 0; c < static_cast<int>(m_rows[r].size()); c++) {
                auto& k = m_rows[r][c];
                bool selected = r == m_row && c == m_col;
                ccColor3B col = k.label.size() > 1 ? ccColor3B{ 52, 72, 124 } : TILE;
                if (k.label == "DONE") col = { 30, 130, 60 };
                if (k.label == "SHIFT" && m_upper) col = { 120, 90, 20 };
                if (selected) col = { 0, 160, 255 };
                k.bg->setColor(col);
                k.bg->setScale(selected ? 1.06f : 1.f);
                if (k.label.size() == 1 && std::isalpha(static_cast<unsigned char>(k.label[0]))) {
                    char shown = m_upper ? static_cast<char>(std::toupper(k.label[0])) : k.label[0];
                    k.text->setString(std::string(1, shown).c_str());
                }
            }
        }
    }

    void keyDown(enumKeyCodes key, double timestamp) override {
        int code = static_cast<int>(key);
        if (code >= 0x41 && code <= 0x5A) return this->type(static_cast<char>('a' + (code - 0x41)));
        if (code >= 0x30 && code <= 0x39) return this->type(static_cast<char>(code));
        switch (key) {
            case enumKeyCodes::KEY_Up: case enumKeyCodes::CONTROLLER_Up: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_UP: return this->move(-1, 0);
            case enumKeyCodes::KEY_Down: case enumKeyCodes::CONTROLLER_Down: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_DOWN: return this->move(1, 0);
            case enumKeyCodes::KEY_Left: case enumKeyCodes::CONTROLLER_Left: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_LEFT: return this->move(0, -1);
            case enumKeyCodes::KEY_Right: case enumKeyCodes::CONTROLLER_Right: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_RIGHT: return this->move(0, 1);
            case enumKeyCodes::CONTROLLER_A: return this->press();
            case enumKeyCodes::KEY_Enter: case enumKeyCodes::CONTROLLER_Start: return this->finish();
            case enumKeyCodes::KEY_Backspace: case enumKeyCodes::CONTROLLER_X:
                if (!m_text.empty()) m_text.pop_back();
                return this->refresh();
            case enumKeyCodes::KEY_Space: case enumKeyCodes::CONTROLLER_Y: return this->type(' ');
            case enumKeyCodes::CONTROLLER_LB: m_upper = !m_upper; return this->refresh();
            case enumKeyCodes::CONTROLLER_B: return this->onClose(nullptr);
            default: break;
        }
        Popup::keyDown(key, timestamp);
    }

public:
    static void open(std::string const& title, std::string initial, size_t maxLen, std::function<void(std::string const&)> onDone) {
        auto ret = new HandheldKeyboard();
        if (ret->init(title, std::move(initial), maxLen, std::move(onDone))) {
            ret->autorelease();
            ret->show();
        } else {
            delete ret;
        }
    }
};

// ===========================================================================
// Base for the console screens: rows of buttons you move through with a pad
// ===========================================================================

class FocusLayer : public CCLayer {
protected:
    std::vector<std::vector<CCMenuItemSpriteExtra*>> m_rows;
    int m_r = 0;
    int m_c = 0;
    CCDrawNode* m_focus = nullptr;
    float m_time = 0.f;

    bool initFocus() {
        this->setKeyboardEnabled(true);
        this->setKeypadEnabled(true);
        m_focus = CCDrawNode::create();
        this->addChild(m_focus, 50);
        this->scheduleUpdate();
        return true;
    }

    void addRow(std::vector<CCMenuItemSpriteExtra*> row) {
        if (!row.empty()) m_rows.push_back(std::move(row));
    }

    CCMenuItemSpriteExtra* focused() {
        if (m_rows.empty()) return nullptr;
        m_r = std::clamp(m_r, 0, static_cast<int>(m_rows.size()) - 1);
        m_c = std::clamp(m_c, 0, static_cast<int>(m_rows[m_r].size()) - 1);
        return m_rows[m_r][m_c];
    }

    void move(int dr, int dc) {
        if (m_rows.empty()) return;
        if (dr != 0) {
            float frac = (m_c + 0.5f) / m_rows[m_r].size();
            m_r = std::clamp(m_r + dr, 0, static_cast<int>(m_rows.size()) - 1);
            m_c = std::clamp(static_cast<int>(frac * m_rows[m_r].size()), 0, static_cast<int>(m_rows[m_r].size()) - 1);
        }
        if (dc != 0) m_c = std::clamp(m_c + dc, 0, static_cast<int>(m_rows[m_r].size()) - 1);
    }

    void update(float dt) override {
        m_time += dt;
        m_focus->clear();
        auto item = this->focused();
        if (!item || !item->getParent()) return;
        auto bb = item->boundingBox();
        auto a = this->convertToNodeSpace(item->getParent()->convertToWorldSpace(bb.origin));
        auto b = this->convertToNodeSpace(item->getParent()->convertToWorldSpace(bb.origin + CCPoint(bb.size.width, bb.size.height)));
        float pad = 3.f;
        CCPoint p1 = { std::min(a.x, b.x) - pad, std::min(a.y, b.y) - pad };
        CCPoint p2 = { std::max(a.x, b.x) + pad, std::max(a.y, b.y) + pad };
        float pulse = 0.7f + 0.3f * std::sin(m_time * 5.f);
        ccColor4F col = { 1.f, 1.f, 1.f, pulse };
        m_focus->drawSegment(p1, { p2.x, p1.y }, 1.4f, col);
        m_focus->drawSegment({ p2.x, p1.y }, p2, 1.4f, col);
        m_focus->drawSegment(p2, { p1.x, p2.y }, 1.4f, col);
        m_focus->drawSegment({ p1.x, p2.y }, p1, 1.4f, col);
    }

    virtual void onBack() = 0;
    virtual void onY() {}

    void keyBackClicked() override { this->onBack(); }

    void keyDown(enumKeyCodes key, double timestamp) override {
        switch (key) {
            case enumKeyCodes::KEY_Up: case enumKeyCodes::CONTROLLER_Up: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_UP: return this->move(-1, 0);
            case enumKeyCodes::KEY_Down: case enumKeyCodes::CONTROLLER_Down: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_DOWN: return this->move(1, 0);
            case enumKeyCodes::KEY_Left: case enumKeyCodes::CONTROLLER_Left: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_LEFT: return this->move(0, -1);
            case enumKeyCodes::KEY_Right: case enumKeyCodes::CONTROLLER_Right: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_RIGHT: return this->move(0, 1);
            case enumKeyCodes::KEY_Enter: case enumKeyCodes::CONTROLLER_A:
                if (auto item = this->focused()) item->activate();
                return;
            case enumKeyCodes::CONTROLLER_B: return this->onBack();
            case enumKeyCodes::CONTROLLER_Y: return this->onY();
            default: break;
        }
        CCLayer::keyDown(key, timestamp);
    }

    static CCLabelBMFont* heading(char const* text, CCPoint pos) {
        auto lbl = CCLabelBMFont::create(text, "bigFont.fnt");
        lbl->setScale(0.42f);
        lbl->setAnchorPoint({ 0.f, 0.5f });
        lbl->setPosition(pos);
        return lbl;
    }

    void addHints(char const* text) {
        auto win = CCDirector::get()->getWinSize();
        auto hint = CCLabelBMFont::create(text, "chatFont.fnt");
        hint->setScale(0.6f);
        hint->setColor(TEXT_DIM);
        hint->setPosition({ win.width / 2, 12.f });
        this->addChild(hint);
    }
};

// ===========================================================================
// Search screen with its own search bar
// ===========================================================================

class HandheldSearch : public FocusLayer {
protected:
    std::string m_query;
    CCLabelBMFont* m_barText = nullptr;

    void runSearch(std::string const& q) {
        auto query = trim(q);
        if (query.empty()) return;
        rememberSearch(query);
        goTo(LevelBrowserLayer::scene(GJSearchObject::create(SearchType::Search, query)));
    }

    void openKeyboard() {
        HandheldKeyboard::open("Search levels", m_query, 20, [this](std::string const& text) {
            m_query = trim(text);
            this->refreshBar();
            this->runSearch(m_query);
        });
    }

    void refreshBar() {
        m_barText->setString(m_query.empty() ? "Search levels, creators or IDs..." : m_query.c_str());
        m_barText->setColor(m_query.empty() ? TEXT_DIM : ccColor3B{ 255, 255, 255 });
        m_barText->limitLabelWidth(330.f, 0.5f, 0.2f);
    }

    static CCMenuItemSpriteExtra* chip(std::string const& text, float w, ccColor3B color, std::function<void()> cb) {
        auto node = CCNode::create();
        node->setContentSize({ w, 30.f });
        auto bg = box({ w, 30.f }, color);
        bg->setPosition({ w / 2, 15.f });
        node->addChild(bg);
        auto lbl = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
        lbl->limitLabelWidth(w - 14.f, 0.4f, 0.15f);
        lbl->setPosition({ w / 2, 15.5f });
        node->addChild(lbl);
        return CCMenuItemExt::createSpriteExtra(node, [cb](CCMenuItemSpriteExtra*) { cb(); });
    }

    bool init() {
        if (!CCLayer::init()) return false;
        auto win = CCDirector::get()->getWinSize();
        this->addChild(background(), -1);

        auto title = heading("Search", { 24.f, win.height - 20.f });
        title->setScale(0.55f);
        this->addChild(title);

        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        this->addChild(menu);

        // ----- the search bar -----
        float barW = 400.f;
        auto barNode = CCNode::create();
        barNode->setContentSize({ barW, 38.f });
        auto barBg = box({ barW, 38.f }, { 12, 20, 44 });
        barBg->setPosition({ barW / 2, 19.f });
        barNode->addChild(barBg);
        if (auto glass = frameSprite({ "gj_findBtn_001.png" })) {
            glass->setScale(0.5f);
            glass->setPosition({ 22.f, 19.f });
            barNode->addChild(glass);
        }
        m_barText = CCLabelBMFont::create("", "bigFont.fnt");
        m_barText->setAnchorPoint({ 0.f, 0.5f });
        m_barText->setPosition({ 42.f, 19.5f });
        barNode->addChild(m_barText);
        this->refreshBar();
        auto bar = CCMenuItemExt::createSpriteExtra(barNode, [this](CCMenuItemSpriteExtra*) { this->openKeyboard(); });
        bar->setPosition({ 24.f + barW / 2, win.height - 62.f });
        menu->addChild(bar);

        auto go = chip("Search", 90.f, { 30, 130, 60 }, [this] {
            if (m_query.empty()) this->openKeyboard();
            else this->runSearch(m_query);
        });
        go->setPosition({ 24.f + barW + 12.f + 45.f, win.height - 62.f });
        menu->addChild(go);
        this->addRow({ bar, go });

        // ----- quick filters -----
        this->addChild(heading("Browse", { 24.f, win.height - 100.f }));
        struct Preset { char const* name; std::function<GJSearchObject*()> make; };
        auto plain = [](SearchType t) { return [t] { return GJSearchObject::create(t); }; };
        auto filtered = [](std::function<void(GJSearchObject*)> set) {
            return [set] {
                auto obj = GJSearchObject::create(SearchType::Search, "");
                set(obj);
                return obj;
            };
        };
        std::vector<Preset> presets = {
            { "Featured", plain(SearchType::Featured) },
            { "Trending", plain(SearchType::Trending) },
            { "Recent", plain(SearchType::Recent) },
            { "Most Liked", plain(SearchType::MostLiked) },
            { "Awarded", plain(SearchType::Awarded) },
            { "Magic", plain(SearchType::Magic) },
            { "Demons", filtered([](GJSearchObject* o) { o->m_difficulty = "-2"; o->m_starFilter = true; }) },
            { "Epic", filtered([](GJSearchObject* o) { o->m_epicFilter = true; }) },
        };
        float chipW = (win.width - 48.f - 3 * 10.f) / 4.f;
        std::vector<CCMenuItemSpriteExtra*> row;
        for (size_t i = 0; i < presets.size(); i++) {
            auto make = presets[i].make;
            auto c = chip(presets[i].name, chipW, { 46, 68, 126 }, [make] { goTo(LevelBrowserLayer::scene(make())); });
            int col = static_cast<int>(i % 4);
            int line = static_cast<int>(i / 4);
            c->setPosition({ 24.f + chipW / 2 + col * (chipW + 10.f), win.height - 132.f - line * 40.f });
            menu->addChild(c);
            row.push_back(c);
            if (row.size() == 4) { this->addRow(row); row.clear(); }
        }

        // ----- recent searches -----
        this->addChild(heading("Recent searches", { 24.f, win.height - 212.f }));
        auto recents = recentSearches();
        if (recents.empty()) {
            auto none = CCLabelBMFont::create("Your searches will show up here", "chatFont.fnt");
            none->setScale(0.7f);
            none->setColor(TEXT_DIM);
            none->setAnchorPoint({ 0.f, 0.5f });
            none->setPosition({ 26.f, win.height - 240.f });
            this->addChild(none);
        } else {
            std::vector<CCMenuItemSpriteExtra*> recentRow;
            float x = 24.f;
            for (auto& text : recents) {
                float w = std::clamp(30.f + static_cast<float>(text.size()) * 8.f, 70.f, 140.f);
                if (x + w > win.width - 24.f) break;
                auto c = chip(text, w, { 70, 45, 110 }, [this, text] {
                    m_query = text;
                    this->refreshBar();
                    this->runSearch(text);
                });
                c->setPosition({ x + w / 2, win.height - 240.f });
                menu->addChild(c);
                recentRow.push_back(c);
                x += w + 8.f;
            }
            this->addRow(recentRow);
        }

        this->addHints("A Select    B Back    Y Type    D-pad / stick to move");
        return this->initFocus();
    }

    void onBack() override;
    void onY() override { this->openKeyboard(); }

public:
    static CCScene* scene() {
        auto layer = new HandheldSearch();
        if (!layer->init()) {
            delete layer;
            return nullptr;
        }
        layer->autorelease();
        auto s = CCScene::create();
        s->addChild(layer);
        return s;
    }
};

// ===========================================================================
// Home screen: Recent cards + App tiles
// ===========================================================================

class HandheldHome : public FocusLayer {
protected:
    CCLabelBMFont* m_clock = nullptr;

    static std::string clockText() {
        auto now = std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &now);
#else
        localtime_r(&now, &tm);
#endif
        char buf[8];
        std::strftime(buf, sizeof(buf), "%H:%M", &tm);
        return buf;
    }

    void tickClock(float) { m_clock->setString(clockText().c_str()); }

    CCMenuItemSpriteExtra* levelCard(GJGameLevel* lvl, CCSize size) {
        int diff = difficultyOf(lvl);
        auto node = CCNode::create();
        node->setContentSize(size);

        auto bg = box(size, difficultyColor(diff));
        bg->setPosition({ size.width / 2, size.height / 2 });
        node->addChild(bg);
        auto shade = box({ size.width, size.height * 0.45f }, { 0, 0, 0 }, 110);
        shade->setPosition({ size.width / 2, size.height * 0.225f });
        node->addChild(shade);

        if (auto face = GJDifficultySprite::create(diff, GJDifficultyName::Short)) {
            face->setScale(0.75f);
            face->setPosition({ size.width / 2, size.height * 0.68f });
            node->addChild(face);
        }

        auto name = CCLabelBMFont::create(lvl->m_levelName.c_str(), "bigFont.fnt");
        name->setAnchorPoint({ 0.f, 0.5f });
        name->limitLabelWidth(size.width - 12.f, 0.38f, 0.12f);
        name->setPosition({ 6.f, size.height * 0.29f });
        node->addChild(name);

        auto by = CCLabelBMFont::create(lvl->m_creatorName.empty() ? "" : fmt::format("by {}", lvl->m_creatorName).c_str(), "chatFont.fnt");
        by->setAnchorPoint({ 0.f, 0.5f });
        by->setColor(TEXT_DIM);
        by->limitLabelWidth(size.width - 12.f, 0.55f, 0.2f);
        by->setPosition({ 6.f, size.height * 0.12f });
        node->addChild(by);

        Ref<GJGameLevel> ref = lvl;
        return CCMenuItemExt::createSpriteExtra(node, [ref](CCMenuItemSpriteExtra*) {
            goTo(LevelInfoLayer::scene(ref, false));
        });
    }

    CCMenuItemSpriteExtra* tile(char const* label, std::initializer_list<char const*> icons, ccColor3B color, std::function<void()> cb) {
        constexpr float S = 54.f;
        auto node = CCNode::create();
        node->setContentSize({ S, S + 16.f });
        auto bg = box({ S, S }, color);
        bg->setPosition({ S / 2, 16.f + S / 2 });
        node->addChild(bg);
        if (auto icon = frameSprite(icons)) {
            float big = std::max(icon->getContentSize().width, icon->getContentSize().height);
            icon->setScale(34.f / big);
            icon->setPosition({ S / 2, 16.f + S / 2 });
            node->addChild(icon);
        } else {
            auto letter = CCLabelBMFont::create(std::string(1, label[0]).c_str(), "bigFont.fnt");
            letter->setScale(0.8f);
            letter->setPosition({ S / 2, 16.f + S / 2 });
            node->addChild(letter);
        }
        auto text = CCLabelBMFont::create(label, "chatFont.fnt");
        text->limitLabelWidth(S + 8.f, 0.55f, 0.2f);
        text->setPosition({ S / 2, 6.f });
        node->addChild(text);
        return CCMenuItemExt::createSpriteExtra(node, [cb](CCMenuItemSpriteExtra*) { cb(); });
    }

    bool init() {
        if (!CCLayer::init()) return false;
        auto win = CCDirector::get()->getWinSize();
        this->addChild(background(), -1);

        // top bar
        auto title = CCLabelBMFont::create("GD Handheld", "bigFont.fnt");
        title->setScale(0.5f);
        title->setAnchorPoint({ 0.f, 0.5f });
        title->setPosition({ 24.f, win.height - 18.f });
        this->addChild(title);

        m_clock = CCLabelBMFont::create(clockText().c_str(), "bigFont.fnt");
        m_clock->setScale(0.45f);
        m_clock->setAnchorPoint({ 1.f, 0.5f });
        m_clock->setPosition({ win.width - 24.f, win.height - 18.f });
        this->addChild(m_clock);
        this->schedule(schedule_selector(HandheldHome::tickClock), 1.f);

        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        this->addChild(menu);

        // ----- Recent -----
        this->addChild(heading("Recent", { 24.f, win.height - 46.f }));
        float cardW = std::min(126.f, (win.width - 48.f - 3 * 10.f) / 4.f);
        CCSize cardSize = { cardW, 96.f };
        float cardY = win.height - 106.f;
        std::vector<CCMenuItemSpriteExtra*> cards;
        auto levels = recentLevels(4);
        for (size_t i = 0; i < levels.size(); i++) {
            auto card = this->levelCard(levels[i], cardSize);
            card->setPosition({ 24.f + cardW / 2 + i * (cardW + 10.f), cardY });
            menu->addChild(card);
            cards.push_back(card);
        }
        if (cards.empty()) {
            auto node = CCNode::create();
            float w = cardW * 2 + 10.f;
            node->setContentSize({ w, cardSize.height });
            auto bg = box({ w, cardSize.height }, TILE);
            bg->setPosition({ w / 2, cardSize.height / 2 });
            node->addChild(bg);
            auto lbl = CCLabelBMFont::create("Play some online levels\nand they'll show up here", "chatFont.fnt");
            lbl->setScale(0.7f);
            lbl->setAlignment(kCCTextAlignmentCenter);
            lbl->setPosition({ w / 2, cardSize.height / 2 });
            node->addChild(lbl);
            auto empty = CCMenuItemExt::createSpriteExtra(node, [](CCMenuItemSpriteExtra*) { goTo(CreatorLayer::scene()); });
            empty->setPosition({ 24.f + w / 2, cardY });
            menu->addChild(empty);
            cards.push_back(empty);
        }
        this->addRow(cards);

        // ----- Apps -----
        this->addChild(heading("Apps", { 24.f, win.height - 172.f }));
        std::vector<CCMenuItemSpriteExtra*> apps = {
            tile("Main Levels", { "GJ_playBtn_001.png" }, { 40, 120, 60 }, [] { goTo(LevelSelectLayer::scene(0)); }),
            tile("Online", { "GJ_creatorBtn_001.png" }, TILE, [] { goTo(CreatorLayer::scene()); }),
            tile("Search", { "gj_findBtn_001.png" }, TILE, [] { goTo(HandheldSearch::scene()); }),
            tile("My Levels", { "GJ_createBtn_001.png", "GJ_creatorBtn_001.png" }, TILE,
                 [] { goTo(LevelBrowserLayer::scene(GJSearchObject::create(SearchType::MyLevels))); }),
            tile("Saved", { "GJ_savedBtn_001.png", "GJ_starBtn_001.png" }, TILE,
                 [] { goTo(LevelBrowserLayer::scene(GJSearchObject::create(SearchType::SavedLevels))); }),
            tile("Icon Kit", { "GJ_garageBtn_001.png" }, TILE, [] { goTo(GJGarageLayer::scene()); }),
            tile("Settings", { "GJ_optionsBtn_001.png" }, TILE, [] { OptionsLayer::create()->showLayer(false); }),
            tile("Classic", { "GJ_menuBtn_001.png", "GJ_arrow_03_001.png" }, { 60, 60, 80 },
                 [] { CCDirector::get()->replaceScene(CCTransitionFade::create(0.35f, MenuLayer::scene(false))); }),
        };
        float tileGap = std::min(14.f, (win.width - 48.f - apps.size() * 54.f) / (apps.size() - 1));
        for (size_t i = 0; i < apps.size(); i++) {
            apps[i]->setPosition({ 24.f + 27.f + i * (54.f + tileGap), win.height - 222.f });
            menu->addChild(apps[i]);
        }
        this->addRow(apps);

        this->addHints("A Select    B Classic menu    Y Search    D-pad / stick to move");
        m_r = 0;
        return this->initFocus();
    }

    void onBack() override {
        CCDirector::get()->replaceScene(CCTransitionFade::create(0.35f, MenuLayer::scene(false)));
    }

    void onY() override { goTo(HandheldSearch::scene()); }

public:
    static CCScene* scene() {
        auto layer = new HandheldHome();
        if (!layer->init()) {
            delete layer;
            return nullptr;
        }
        layer->autorelease();
        auto s = CCScene::create();
        s->addChild(layer);
        return s;
    }
};

void HandheldSearch::onBack() {
    CCDirector::get()->popScene();
}

static void openHome() {
    if (auto s = HandheldHome::scene()) {
        CCDirector::get()->replaceScene(CCTransitionFade::create(0.35f, s));
    }
}

// ===========================================================================
// Hooks
// ===========================================================================

class $modify(HandheldMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;

        if (Mod::get()->getSettingValue<bool>("menu-button")) {
            auto spr = ButtonSprite::create("Handheld", "bigFont.fnt", "GJ_button_04.png", 0.8f);
            spr->setScale(0.55f);
            auto btn = CCMenuItemExt::createSpriteExtra(spr, [](CCMenuItemSpriteExtra*) { openHome(); });
            btn->setID("handheld-home-button"_spr);
            if (auto bottom = this->getChildByID("bottom-menu")) {
                bottom->addChild(btn);
                bottom->updateLayout();
            } else {
                auto menu = CCMenu::create();
                menu->setPosition({ 60.f, 30.f });
                menu->addChild(btn);
                this->addChild(menu, 10);
            }
        }

        static bool launched = false;
        if (!launched) {
            launched = true;
            auto mode = Mod::get()->getSettingValue<std::string>("open-on-launch");
            bool open = mode == "Always" || (mode == "Controller connected" && PlatformToolbox::isControllerConnected());
            if (open) Loader::get()->queueInMainThread([] { openHome(); });
        }
        return true;
    }
};

class $modify(HandheldLevelInfo, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;
        if (level) rememberLevel(level->m_levelID.value());
        return true;
    }
};
