// CURRENT DETECTOR — aviso de corriente sin contacto.
// Cardputer ADV. Cable aislado solo en G3 (primer pin de la fila izquierda).
// Solo pita si oye el zumbido de 50 Hz de un enchufe. Mover el aparato no basta.
// M silencio    ENT vuelve a medir el aire    H ayuda
// No toques cobre pelado ni metas el cable en un enchufe.

#include <M5Cardputer.h>
#include <M5GFX.h>

#include <driver/gpio.h>
#include <math.h>

#include <stdio.h>

constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

constexpr uint16_t COL_BG    = rgb565(8, 10, 14);
constexpr uint16_t COL_BAR   = rgb565(14, 17, 22);
constexpr uint16_t COL_EDGE  = rgb565(42, 56, 70);
constexpr uint16_t COL_TEXT  = rgb565(232, 236, 240);
constexpr uint16_t COL_MUTED = rgb565(138, 150, 162);
constexpr uint16_t COL_GREEN = rgb565(64, 230, 130);
constexpr uint16_t COL_RED   = rgb565(255, 72, 78);
constexpr uint16_t COL_AMBER = rgb565(255, 186, 48);
constexpr uint16_t COL_DIM   = rgb565(36, 46, 58);

constexpr int PIN_ADC = 3;
constexpr int SAMPLE_N = 200;
constexpr int SAMPLE_US = 200;
constexpr float SAMPLE_HZ = 1000000.f / (float)SAMPLE_US;
constexpr int SPEAKER_VOL = 160;
constexpr int AIR_N = 24;
constexpr int BAR_N = 10;
constexpr int HIT_NEED = 8;
constexpr int HELP_N = 5;

static const lgfx::IFont* F_S = &fonts::Font0;
static const lgfx::IFont* F_M = &fonts::Font2;

static M5Canvas canvas(&M5Cardputer.Display);
static int samples[SAMPLE_N];
static float wave[SAMPLE_N];
static float mains = 0.f;
static float quiet = 8.f;
static float quietRms = 8.f;
static float noise = 3.f;
static bool gotAir = false;
static int airN = 0;
static float airBuf[AIR_N];
static float airRmsBuf[AIR_N];
static int hits = 0;
static bool live = false;
static int bars = 0;
static float liveT = 0.f;
static bool audioOn = true;
static bool helpOn = true;
static int helpPage = 0;

static void say(const char* text, int x, int y, const lgfx::IFont* font, uint16_t color, uint8_t datum) {
    canvas.setFont(font);
    canvas.setTextColor(color);
    canvas.setTextDatum(datum);
    canvas.drawString(text ? text : "", x, y);
}

static void beginAir() {
    gotAir = false;
    airN = 0;
    hits = 0;
    live = false;
    bars = 0;
    liveT = 0.f;
    mains = 0.f;
    M5Cardputer.Speaker.stop();
}

static bool enterPressed() {
    auto state = M5Cardputer.Keyboard.keysState();
    bool enter = state.enter;
    static bool prevEnter = false;
    bool edge = enter && !prevEnter;
    prevEnter = enter;
    return edge;
}

static bool mutePressed() {
    auto state = M5Cardputer.Keyboard.keysState();
    bool mute = false;
    for (char ch : state.word) {
        if (ch == 'm' || ch == 'M') mute = true;
    }
    static bool prevMute = false;
    bool edge = mute && !prevMute;
    prevMute = mute;
    return edge;
}

static bool helpPressed() {
    auto state = M5Cardputer.Keyboard.keysState();
    bool help = false;
    for (char ch : state.word) {
        if (ch == 'h' || ch == 'H') help = true;
    }
    static bool prevHelp = false;
    bool edge = help && !prevHelp;
    prevHelp = help;
    return edge;
}

static int helpMove() {
    auto state = M5Cardputer.Keyboard.keysState();
    int move = 0;
    for (char ch : state.word) {
        if (ch == ',' || ch == '<' || ch == ';' || ch == ':') move = -1;
        if (ch == '/' || ch == '?' || ch == '.' || ch == '>') move = 1;
    }
    static int prev = 0;
    int edge = (move != 0 && prev == 0) ? move : 0;
    prev = move;
    return edge;
}

static float goertzel(const float* x, int n, float freq) {
    float w = 2.f * 3.14159265f * freq / SAMPLE_HZ;
    float coeff = 2.f * cosf(w);
    float s1 = 0.f;
    float s2 = 0.f;
    for (int i = 0; i < n; ++i) {
        float s0 = x[i] + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    float power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    if (power < 0.f) power = 0.f;
    return sqrtf(power) * 2.f / (float)n;
}

static int countCrossings(const float* x, int n, float hyst) {
    int zc = 0;
    int state = 0;
    for (int i = 0; i < n; ++i) {
        if (state <= 0 && x[i] > hyst) {
            if (state < 0) zc++;
            state = 1;
        } else if (state >= 0 && x[i] < -hyst) {
            if (state > 0) zc++;
            state = -1;
        }
    }
    return zc;
}

static void lockAir() {
    for (int i = 1; i < airN; ++i) {
        float v = airBuf[i];
        int j = i;
        while (j > 0 && airBuf[j - 1] > v) {
            airBuf[j] = airBuf[j - 1];
            j--;
        }
        airBuf[j] = v;
    }
    float lo = airBuf[airN / 5];
    quiet = airBuf[airN - 1];
    noise = quiet - lo;
    if (noise < 2.f) noise = 2.f;
    if (quiet < 4.f) quiet = 4.f;

    for (int i = 1; i < airN; ++i) {
        float v = airRmsBuf[i];
        int j = i;
        while (j > 0 && airRmsBuf[j - 1] > v) {
            airRmsBuf[j] = airRmsBuf[j - 1];
            j--;
        }
        airRmsBuf[j] = v;
    }
    quietRms = airRmsBuf[airN - 1];
    if (quietRms < 4.f) quietRms = 4.f;
    gotAir = true;
}

static void sampleBurst() {
    uint32_t t0 = micros();
    int32_t sum = 0;
    for (int i = 0; i < SAMPLE_N; ++i) {
        int value = analogRead(PIN_ADC);
        if (value < 0) value = 0;
        if (value > 4095) value = 4095;
        samples[i] = value;
        sum += value;
        uint32_t due = t0 + (uint32_t)(i + 1) * (uint32_t)SAMPLE_US;
        while ((int32_t)(due - micros()) > 0) {
        }
    }

    float mean = (float)sum / (float)SAMPLE_N;
    float first = (float)samples[0] - mean;
    float last = (float)samples[SAMPLE_N - 1] - mean;
    float slope = (last - first) / (float)(SAMPLE_N - 1);
    float acc = 0.f;
    for (int i = 0; i < SAMPLE_N; ++i) {
        float centered = (float)samples[i] - mean;
        float detrend = centered - slope * ((float)i - (float)(SAMPLE_N - 1) * 0.5f);
        wave[i] = detrend;
        acc += detrend * detrend;
    }
    float rms = sqrtf(acc / (float)SAMPLE_N);
    float tone50 = goertzel(wave, SAMPLE_N, 50.f);
    float tone60 = goertzel(wave, SAMPLE_N, 60.f);
    float tone = tone50 > tone60 ? tone50 : tone60;
    if (mains <= 0.f) mains = tone;
    else mains += 0.40f * (tone - mains);

    float hyst = rms * 0.28f;
    if (hyst < 4.f) hyst = 4.f;
    int zc = countCrossings(wave, SAMPLE_N, hyst);
    bool shaped = zc >= 3 && zc <= 6;
    bool tonal = rms > 4.f && tone > rms * 0.55f;
    bool mainsLike = shaped && tonal;

    if (!gotAir) {
        if (airN < AIR_N) {
            airBuf[airN] = tone;
            airRmsBuf[airN] = rms;
            airN++;
        }
        live = false;
        hits = 0;
        bars = 0;
        liveT = 0.f;
        if (airN >= AIR_N) lockAir();
        return;
    }

    // Hand and room hum stay below a plug. Only a large, close jump counts.
    float thr = quiet * 5.0f;
    if (thr < quiet + 70.f) thr = quiet + 70.f;
    if (thr < 80.f) thr = 80.f;
    float offLvl = quiet * 2.2f;
    if (offLvl < quiet + 20.f) offLvl = quiet + 20.f;
    bool jumped = rms >= quietRms * 2.4f && rms >= quietRms + 10.f;
    bool strong = mainsLike && jumped && mains >= thr;

    if (strong) {
        if (hits < HIT_NEED) hits++;
    } else {
        hits = 0;
    }
    live = hits >= HIT_NEED;

    if (!live && mains < offLvl) {
        quiet = quiet * 0.995f + mains * 0.005f;
        if (quiet < 4.f) quiet = 4.f;
        quietRms = quietRms * 0.995f + rms * 0.005f;
        if (quietRms < 4.f) quietRms = 4.f;
    }

    liveT = 0.f;
    bars = 0;
    if (live) {
        float span = thr * 1.4f;
        if (span < 20.f) span = 20.f;
        liveT = (mains - thr) / span;
        if (liveT < 0.f) liveT = 0.f;
        if (liveT > 1.f) liveT = 1.f;
        bars = 3 + (int)(liveT * (float)(BAR_N - 3) + 0.5f);
        if (bars < 3) bars = 3;
        if (bars > BAR_N) bars = BAR_N;
    } else if (mainsLike && mains > thr * 0.55f) {
        bars = 2;
    } else if (mainsLike && mains > quiet * 1.8f) {
        bars = 1;
    }
}

static void serviceAudio() {
    static bool sounding = false;
    static uint32_t nextBeep = 0;
    uint32_t now = millis();
    bool want = audioOn && gotAir && live && !helpOn;
    if (!want) {
        if (sounding) {
            M5Cardputer.Speaker.stop();
            sounding = false;
        }
        nextBeep = now;
        return;
    }
    if ((int32_t)(now - nextBeep) < 0) return;
    M5Cardputer.Speaker.tone(2400, 40);
    int period = 380 - (int)(liveT * 280.f);
    if (period < 70) period = 70;
    nextBeep = now + (uint32_t)period;
    sounding = true;
}

static void setLamp() {
    if (!M5.Led.isEnabled()) return;
    static int last = -1;
    static bool lastOn = false;
    int mode = helpOn ? 0 : (!gotAir ? 0 : (live ? 2 : 1));
    bool on = true;
    if (mode == 2) {
        int period = 380 - (int)(liveT * 280.f);
        if (period < 70) period = 70;
        on = ((millis() / (uint32_t)(period / 2)) & 1) == 0;
    }
    if (mode == last && on == lastOn) return;
    last = mode;
    lastOn = on;
    if (mode == 0) {
        M5.Led.setBrightness(40);
        M5.Led.setAllColor(40, 40, 40);
    } else if (mode == 1) {
        M5.Led.setBrightness(90);
        M5.Led.setAllColor(0, 220, 70);
    } else if (on) {
        M5.Led.setBrightness(220);
        M5.Led.setAllColor(255, 0, 0);
    } else {
        M5.Led.setBrightness(0);
        M5.Led.setAllColor(0, 0, 0);
    }
}

static void drawBars(uint16_t accent) {
    const int x0 = 18;
    const int yBase = 108;
    const int gap = 4;
    const int bw = 16;
    for (int i = 0; i < BAR_N; ++i) {
        int h = 8 + i * 3;
        int x = x0 + i * (bw + gap);
        int y = yBase - h;
        bool on = i < bars;
        canvas.fillRoundRect(x, y, bw, h, 2, on ? accent : COL_DIM);
    }
}

static void drawHelp() {
    static const char* titles[HELP_N] = {"G3", "WIRE", "SAFETY", "USE", "LIMITS"};
    static const char* lines[HELP_N][5] = {
        {"Strip 5 mm so it fits.", "Bare end goes in G3.", "", "", ""},
        {"Cut 5-10 cm of wire.", "Strip only one end.", "About 5 mm of copper.", "That bare end goes", "into the G3 pin."},
        {"No direct contact.", "Stay off live metal.", "Insulated tip only.", "Never into a socket.", "Dry hands. Stop if unsure."},
        {"Hold still in the air.", "Wait until CLEAR.", "Move slowly to the wall.", "Near an outlet or box.", "ENT measures air again."},
        {"This is only a helper.", "It can miss a live wire.", "It is not a safety meter.", "Never work on live mains.", "Use a proper tester."},
    };

    canvas.fillSprite(COL_BG);
    canvas.fillRect(0, 0, 240, 16, COL_BAR);
    canvas.drawFastHLine(0, 16, 240, COL_EDGE);
    say("HELP", 6, 4, F_S, COL_TEXT, TL_DATUM);
    char page[24];
    snprintf(page, sizeof(page), "Page %d of %d", helpPage + 1, HELP_N);
    say(page, 234, 4, F_S, COL_MUTED, TR_DATUM);

    if (helpPage == 0) {
        say(lines[0][0], 120, 20, F_S, COL_TEXT, TC_DATUM);
        say(lines[0][1], 120, 32, F_S, COL_TEXT, TC_DATUM);
        canvas.setTextSize(2);
        say("G3", 120, 42, F_M, COL_AMBER, TC_DATUM);
        canvas.setTextSize(1);
        for (int row = 0; row < 2; ++row) {
            for (int p = 0; p < 7; ++p) {
                bool g3 = row == 1 && p == 6;
                canvas.fillCircle(42 + p * 26, 86 + row * 14, 4, g3 ? COL_AMBER : COL_DIM);
            }
        }
        say("G3", 198, 108, F_S, COL_AMBER, TC_DATUM);
        say("<  Page 1 of 5  >", 120, 122, F_S, COL_MUTED, TC_DATUM);
        return;
    }

    uint16_t titleCol = helpPage == 2 ? COL_RED : COL_AMBER;
    say(titles[helpPage], 120, 26, F_M, titleCol, TC_DATUM);
    for (int i = 0; i < 5; ++i) {
        uint16_t lineCol = helpPage == 2 ? COL_RED : COL_TEXT;
        say(lines[helpPage][i], 16, 48 + i * 12, F_S, lineCol, TL_DATUM);
    }
    char foot[40];
    snprintf(foot, sizeof(foot), "<  Page %d of %d  >", helpPage + 1, HELP_N);
    say(foot, 120, 122, F_S, COL_MUTED, TC_DATUM);
}

static void drawScreen() {
    if (helpOn) {
        drawHelp();
        return;
    }

    canvas.fillSprite(COL_BG);
    canvas.fillRect(0, 0, 240, 16, COL_BAR);
    canvas.drawFastHLine(0, 16, 240, COL_EDGE);
    say("CURRENT DETECTOR", 6, 4, F_S, COL_TEXT, TL_DATUM);
    say(audioOn ? "BEEP" : "MUTE", 234, 4, F_S, audioOn ? COL_AMBER : COL_MUTED, TR_DATUM);

    uint16_t accent = !gotAir ? COL_AMBER : (live ? COL_RED : COL_GREEN);
    if (!gotAir) {
        say("HOLD IN AIR", 120, 28, F_M, COL_AMBER, TC_DATUM);
        say("keep still", 120, 48, F_S, COL_MUTED, TC_DATUM);
    } else if (live) {
        say("CURRENT", 120, 26, F_M, COL_RED, TC_DATUM);
        say("live outlet nearby", 120, 46, F_S, COL_TEXT, TC_DATUM);
    } else {
        say("CLEAR", 120, 26, F_M, COL_GREEN, TC_DATUM);
        say("no current", 120, 46, F_S, COL_MUTED, TC_DATUM);
    }

    drawBars(accent);
    say("Wire in G3   H help   M mute", 120, 122, F_S, COL_MUTED, TC_DATUM);
}

void setup() {
    auto cfg = M5.config();
    cfg.fallback_board = m5::board_t::board_M5CardputerADV;
    cfg.internal_spk = true;
    cfg.internal_mic = false;
    cfg.internal_imu = false;
    cfg.internal_rtc = false;
    cfg.external_imu = false;
    cfg.external_rtc = false;
    cfg.clear_display = true;

    M5Cardputer.begin(cfg, true);
    M5Cardputer.Display.setRotation(0);
    if (M5Cardputer.Display.width() < M5Cardputer.Display.height()) {
        M5Cardputer.Display.setRotation(1);
    }
    M5Cardputer.Display.setBrightness(200);
    M5Cardputer.Display.fillScreen(COL_BG);

    M5Cardputer.Speaker.setVolume(SPEAKER_VOL);
    M5Cardputer.Speaker.setAllChannelVolume(SPEAKER_VOL);
    M5Cardputer.Speaker.begin();
    Serial.begin(115200);

    gpio_reset_pin((gpio_num_t)PIN_ADC);
    pinMode(PIN_ADC, INPUT);
    gpio_set_pull_mode((gpio_num_t)PIN_ADC, GPIO_FLOATING);
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);
    analogSetPinAttenuation(PIN_ADC, ADC_11db);
    for (int i = 0; i < 16; ++i) analogRead(PIN_ADC);

    canvas.setColorDepth(16);
    canvas.setTextWrap(false);
    if (!canvas.createSprite(240, 135)) {
        M5Cardputer.Display.setFont(F_S);
        M5Cardputer.Display.setTextColor(COL_TEXT, COL_BG);
        M5Cardputer.Display.setCursor(8, 56);
        M5Cardputer.Display.println("Not enough RAM for the screen");
        while (true) delay(500);
    }
    beginAir();
    Serial.println("CURRENT DETECTOR ready. Hold still in air.");
}

void loop() {
    M5Cardputer.update();
    bool enter = enterPressed();
    if (helpPressed()) {
        helpOn = !helpOn;
        helpPage = 0;
        if (!helpOn && !gotAir) beginAir();
    }
    if (helpOn) {
        int move = helpMove();
        if (move < 0 && helpPage > 0) helpPage--;
        if (move > 0 && helpPage + 1 < HELP_N) helpPage++;
        if (enter) {
            if (helpPage + 1 < HELP_N) helpPage++;
            else {
                helpOn = false;
                if (!gotAir) beginAir();
            }
        }
    } else if (enter) {
        beginAir();
    }
    if (mutePressed()) {
        audioOn = !audioOn;
        if (!audioOn) M5Cardputer.Speaker.stop();
    }
    if (helpOn) {
        live = false;
        hits = 0;
        bars = 0;
        liveT = 0.f;
        M5Cardputer.Speaker.stop();
    } else {
        sampleBurst();
    }
    setLamp();
    serviceAudio();
    drawScreen();
    canvas.pushSprite(0, 0);

    static uint32_t logAt = 0;
    uint32_t now = millis();
    if ((int32_t)(now - logAt) >= 0) {
        logAt = now + 400;
        Serial.printf("mains=%5.1f air=%5.1f hits=%d %s\n", mains, quiet, hits,
                      !gotAir ? "AIR" : (live ? "CURRENT" : "CLEAR"));
    }
}
