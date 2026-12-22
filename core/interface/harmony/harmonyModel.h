#ifndef INTERFACE_HARMONY_MODEL_H_
#define INTERFACE_HARMONY_MODEL_H_
#include "harmony/harmonyPadContext.h"
#include "harmonyEngine.h"
#include <stdint.h>
namespace harmonyModel {
struct Settings {
    uint8_t key = 0;
    uint8_t scale = 0; // 0 = Major, 1 = Natural minor
    uint8_t adventurousness = 2;
    uint8_t voiceLeadingFreedom = 2;
    uint8_t low = 36;
    uint8_t high = 84;
};
void initialize();
bool setProjectIdentity(const char* path, const char* name);
harmonyEngine::Status generate();
Settings getSettings();
bool setSettings(const Settings& settings);
bool hasGenerated();
bool hasAttempted();
harmonyEngine::Status lastStatus();
uint32_t lastSeed();
const char* statusLabel();
const char* seedLabel();
const harmonyPad::NoteGrid& noteGrid();
uint8_t noteAt(uint8_t column, uint8_t voice);
const char* chordLabel(uint8_t column);
const char* qualityLabel(uint8_t column);
const char* functionLabel(uint8_t column);
const char* spanLabel(uint8_t column);
const char* noteRoleLabel(uint8_t column, uint8_t voice);
}
#endif
