#pragma once
#include <vector>
#include "Spec.h"
namespace kuznya
{
struct Preset { const char* name; std::vector<int> on; std::vector<std::pair<int, float>> set; };
inline const std::vector<Preset>& presets()
{
    static const std::vector<Preset> list {
        { "Порожньо", {}, {} },
        { "Дарксинт бас", { mDrive, mAmp, mPump }, { { drType, 0 }, { drGain, 0.8f }, { drLow, 90 }, { drTone, 1.0f }, { amType, 1 }, { amGain, 0.35f }, { amCab, 0 }, { amBass, 1 }, { amMid, -1 }, { amTreb, 6 }, { amLevel, 6 }, { puAmt, 0.65f } } },
        { "Кіберпанк бас", { mDrive, mMod, mReverb, mPump }, { { drType, 4 }, { drGain, 0.8f }, { drLow, 100 }, { drTone, 0.95f }, { moType, 2 }, { moRate, 0.2f }, { moMix, 0.5f }, { reType, 0 }, { reDecay, 0.7f }, { reLow, 350 }, { reMix, 0.2f }, { puAmt, 0.75f } } },
        { "Acid 303", { mAcid, mPedal, mDelay }, { { acCut, 320 }, { acRes, 0.88f }, { acEnv, 0.65f }, { acDec, 140 }, { acDrive, 0.4f }, { peType, 1 }, { peGain, 0.3f }, { peTone, 0.7f }, { peLevel, -3 }, { deTime, 3 }, { deFeed, 0.35f }, { deMix, 0.2f } } },
        { "Acid сам грає", { mAcid, mDrive, mDelay }, { { acCut, 700 }, { acRes, 0.85f }, { acEnv, 0.2f }, { acLfo, 0.65f }, { acRate, 4 }, { acShape, 2 }, { drType, 0 }, { drGain, 0.4f }, { deTime, 5 }, { deMix, 0.18f } } },
        { "Метал ритм", { mGate, mPedal, mAmp }, { { gaThr, -42 }, { gaRel, 40 }, { peType, 0 }, { peGain, 0.12f }, { peTone, 0.45f }, { peLevel, 3 }, { amType, 2 }, { amGain, 0.5f }, { amBass, 3 }, { amMid, -1 }, { amTreb, 0 }, { amCab, 2 } } },
        { "Шведська бензопила", { mGate, mPedal, mAmp }, { { gaThr, -40 }, { peType, 3 }, { peGain, 0.9f }, { peTone, 0.75f }, { amType, 1 }, { amGain, 0.2f }, { amCab, 2 } } },
        { "Соло гітара 80-х", { mGate, mPedal, mAmp, mMod, mDelay, mReverb }, { { gaThr, -50 }, { gaRel, 200 }, { peType, 0 }, { peGain, 0.35f }, { peTone, 0.6f }, { amType, 2 }, { amGain, 0.45f }, { amMid, 3 }, { amCab, 1 }, { moMix, 0.3f }, { deTime, 2 }, { deMix, 0.25f }, { reType, 1 }, { reMix, 0.25f } } },
        { "Фузз-стіна", { mPedal, mAmp, mReverb }, { { peType, 2 }, { peGain, 0.7f }, { amType, 1 }, { amGain, 0.2f }, { amCab, 3 }, { reType, 1 }, { reDecay, 3.5f }, { reMix, 0.3f } } },
        { "Синтвейв лід", { mDrive, mMod, mDelay, mReverb }, { { drType, 0 }, { drGain, 0.25f }, { moMix, 0.55f }, { deTime, 3 }, { deFeed, 0.45f }, { deMix, 0.3f }, { reType, 1 }, { reDecay, 3 }, { reMix, 0.3f } } },
        { "Неоновий пад", { mMod, mReverb, mPump }, { { moRate, 0.35f }, { moDepth, 0.7f }, { moMix, 0.7f }, { reType, 3 }, { reDecay, 7 }, { reMix, 0.5f }, { reMove, 0.6f }, { puAmt, 0.5f } } },
        { "Космічний зал", { mReverb }, { { reType, 2 }, { reDecay, 9 }, { rePre, 40 }, { reHigh, 5500 }, { reMix, 0.45f }, { reMove, 0.6f } } },
        { "Снер із 80-х", { mReverb }, { { reType, 4 }, { reDecay, 2 }, { rePre, 5 }, { reHigh, 9000 }, { reLow, 200 }, { reMix, 0.7f } } },
        { "Розбиті барабани", { mDrive, mReverb }, { { drType, 1 }, { drGain, 0.55f }, { drLow, 90 }, { drMix, 0.55f }, { reType, 0 }, { reDecay, 0.6f }, { reMix, 0.2f } } },
        { "Зламаний термінал", { mDrive, mAcid, mDelay }, { { drType, 3 }, { drGain, 0.6f }, { acCut, 2500 }, { acRes, 0.5f }, { acEnv, 0 }, { acLfo, 0.4f }, { acRate, 5 }, { acShape, 2 }, { deTime, 6 }, { deMix, 0.25f } } } };
    return list;
}
}
