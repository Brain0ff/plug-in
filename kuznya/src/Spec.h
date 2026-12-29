#pragma once
#include <array>

namespace kuznya
{
enum Module { mGate, mAcid, mPedal, mDrive, mAmp, mMod, mDelay, mReverb, mPump, numModules, mMaster = numModules };

struct ModuleInfo { const char* id; const char* name; const char* host; unsigned colour; const char* hint; };
inline constexpr std::array<ModuleInfo, numModules + 1> modules {{
    { "gate",   "Гейт",      "Gate",       0xff8fa3bf, "глушить шум і хвости між нотами" },
    { "acid",   "Acid",      "Acid",       0xffc6ff3d, "фільтр, що кричить: крути резонанс і огинаючу" },
    { "pedal",  "Педаль",    "Pedal",      0xffff9f43, "класичні гітарні перегрузи" },
    { "drive",  "Дисторшн",  "Distortion", 0xffff4d5e, "для синтів: низ можна лишити чистим" },
    { "amp",    "Підсилювач","Amp",        0xffffd24a, "голова і кабінет для гітари" },
    { "mod",    "Модуляція", "Modulation", 0xff4de3d0, "хорус 80-х, фленджер, фейзер" },
    { "delay",  "Ділей",     "Delay",      0xff4da3ff, "луна в темпі треку" },
    { "reverb", "Ревер",     "Reverb",     0xffb07cff, "від кімнати до космосу і гейта 80-х" },
    { "pump",   "Пампінг",   "Pump",       0xffff5fc4, "качає гучність під біт, наче сайдчейн" },
    { "master", "Вихід",     "Output",     0xffe8eaf0, "загальна гучність і ширина, лімітер завжди ввімкнений" } }};

// id, module, label, host name, min, max, default, centre (0 = linear), unit, choices ("" = knob)
#define KUZNYA_PARAMS(X) \
 X(gaThr,   mGate,   "Поріг",       "Threshold",  -80, 0, -45, 0, "дБ", "") \
 X(gaRel,   mGate,   "Спад",        "Release",    5, 500, 60, 80, "мс", "") \
 X(acCut,   mAcid,   "Частота",     "Cutoff",     40, 12000, 600, 700, "Гц", "") \
 X(acRes,   mAcid,   "Резонанс",    "Resonance",  0, 1, 0.7f, 0, "%", "") \
 X(acEnv,   mAcid,   "Огинаюча",    "Envelope",   -1, 1, 0.5f, 0, "%", "") \
 X(acDec,   mAcid,   "Спад",        "Decay",      20, 1000, 180, 200, "мс", "") \
 X(acLfo,   mAcid,   "Рух",         "LFO Depth",  0, 1, 0, 0, "%", "") \
 X(acRate,  mAcid,   "Крок руху",   "LFO Rate",   0, 5, 3, 0, "", "1 такт|1/2|1/4|1/8|1/16|1/32") \
 X(acShape, mAcid,   "Форма руху",  "LFO Shape",  0, 2, 0, 0, "", "Хвиля|Пилка|Випадково") \
 X(acDrive, mAcid,   "Перегруз",    "Drive",      0, 1, 0.3f, 0, "%", "") \
 X(peType,  mPedal,  "Модель",      "Model",      0, 3, 0, 0, "", "Зелений овердрайв|Щур|Фузз|Бензопила") \
 X(peGain,  mPedal,  "Гейн",        "Gain",       0, 1, 0.5f, 0, "%", "") \
 X(peTone,  mPedal,  "Тон",         "Tone",       0, 1, 0.5f, 0, "%", "") \
 X(peLevel, mPedal,  "Гучність",    "Level",      -24, 12, 0, 0, "дБ", "") \
 X(drType,  mDrive,  "Тип",         "Type",       0, 4, 0, 0, "", "Лампа|Жорсткий кліп|Фолдер|Бітокрашер|Індастріал") \
 X(drGain,  mDrive,  "Драйв",       "Drive",      0, 1, 0.5f, 0, "%", "") \
 X(drTone,  mDrive,  "Тон",         "Tone",       0, 1, 0.7f, 0, "%", "") \
 X(drLow,   mDrive,  "Чистий низ",  "Clean Below",20, 500, 20, 100, "Гц", "") \
 X(drMix,   mDrive,  "Мікс",        "Mix",        0, 1, 1, 0, "%", "") \
 X(drLevel, mDrive,  "Гучність",    "Level",      -24, 12, 0, 0, "дБ", "") \
 X(amType,  mAmp,    "Канал",       "Channel",    0, 2, 2, 0, "", "Чистий|Кранч|Хай-гейн") \
 X(amGain,  mAmp,    "Гейн",        "Gain",       0, 1, 0.5f, 0, "%", "") \
 X(amBass,  mAmp,    "Низ",         "Bass",       -12, 12, 0, 0, "дБ", "") \
 X(amMid,   mAmp,    "Середина",    "Middle",     -12, 12, 0, 0, "дБ", "") \
 X(amTreb,  mAmp,    "Верх",        "Treble",     -12, 12, 0, 0, "дБ", "") \
 X(amCab,   mAmp,    "Кабінет",     "Cabinet",    0, 3, 2, 0, "", "Без кабінету|1x12|4x12|4x12 темний") \
 X(amLevel, mAmp,    "Гучність",    "Level",      -24, 12, 0, 0, "дБ", "") \
 X(moType,  mMod,    "Тип",         "Type",       0, 2, 0, 0, "", "Хорус|Фленджер|Фейзер") \
 X(moRate,  mMod,    "Швидкість",   "Rate",       0.05f, 8, 0.6f, 0.8f, "Гц", "") \
 X(moDepth, mMod,    "Глибина",     "Depth",      0, 1, 0.5f, 0, "%", "") \
 X(moFeed,  mMod,    "Фідбек",      "Feedback",   0, 0.95f, 0.3f, 0, "%", "") \
 X(moMix,   mMod,    "Мікс",        "Mix",        0, 1, 0.5f, 0, "%", "") \
 X(deTime,  mDelay,  "Час",         "Time",       0, 6, 3, 0, "", "1/2|1/4 з крапкою|1/4|1/8 з крапкою|1/8|1/8 тріоль|1/16") \
 X(deMode,  mDelay,  "Режим",       "Mode",       0, 1, 1, 0, "", "Стерео|Пінг-понг") \
 X(deFeed,  mDelay,  "Повтори",     "Feedback",   0, 1, 0.4f, 0, "%", "") \
 X(deTone,  mDelay,  "Тон",         "Tone",       500, 14000, 4500, 3500, "Гц", "") \
 X(deWow,   mDelay,  "Плівка",      "Tape Wow",   0, 1, 0.2f, 0, "%", "") \
 X(deMix,   mDelay,  "Мікс",        "Mix",        0, 1, 0.25f, 0, "%", "") \
 X(reType,  mReverb, "Простір",     "Space",      0, 4, 1, 0, "", "Кімната|Зал|Космос|Шимер|Гейт 80-х") \
 X(reDecay, mReverb, "Згасання",    "Decay",      0.2f, 20, 2.5f, 3, "с", "") \
 X(rePre,   mReverb, "Затримка",    "Predelay",   0, 200, 15, 40, "мс", "") \
 X(reSize,  mReverb, "Розмір",      "Size",       0.4f, 1.6f, 1, 0, "%", "") \
 X(reHigh,  mReverb, "Зріз верху",  "High Cut",   800, 18000, 7000, 5000, "Гц", "") \
 X(reLow,   mReverb, "Зріз низу",   "Low Cut",    20, 800, 150, 150, "Гц", "") \
 X(reMove,  mReverb, "Рух",         "Modulation", 0, 1, 0.4f, 0, "%", "") \
 X(reMix,   mReverb, "Мікс",        "Mix",        0, 1, 0.25f, 0, "%", "") \
 X(puRate,  mPump,   "Крок",        "Rate",       0, 3, 1, 0, "", "1/2|1/4|1/8|1/16") \
 X(puAmt,   mPump,   "Глибина",     "Depth",      0, 1, 0.7f, 0, "%", "") \
 X(puLen,   mPump,   "Довжина",     "Length",     0.1f, 1, 0.7f, 0, "%", "") \
 X(puCurve, mPump,   "Крива",       "Curve",      0.5f, 4, 1.5f, 0, "", "") \
 X(inGain,  mMaster, "Вхід",        "Input",      -24, 24, 0, 0, "дБ", "") \
 X(outGain, mMaster, "Вихід",       "Output",     -24, 24, 0, 0, "дБ", "") \
 X(width,   mMaster, "Ширина",      "Width",      0, 2, 1, 0, "%", "")

enum Param {
#define X(id, ...) id,
    KUZNYA_PARAMS(X)
#undef X
    numParams
};

struct ParamInfo { const char* id; int module; const char* name; const char* host; float lo, hi, def, centre; const char* unit; const char* choices; };
inline constexpr std::array<ParamInfo, numParams> params {{
#define X(id, m, n, h, lo, hi, d, c, u, ch) { #id, m, n, h, lo, hi, d, c, u, ch },
    KUZNYA_PARAMS(X)
#undef X
}};
inline constexpr bool isChoice (int p) { return params[(size_t) p].choices[0] != 0; }
}
