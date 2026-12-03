#pragma once
#include <Arduino.h>
#include "keys.h"

enum VoiceScreen : uint8_t {
    VSCR_LIST = 0,
    VSCR_CARD,
    VSCR_TRANSCRIPT,
    VSCR_REC,
    VSCR_SAVED
};

bool voiceBegin();

void voiceListEnter();
void voiceCardEnter(int index);
void voiceCardLeave();

void voiceRecordRequest();
void voiceRecordRun();

void voicePlay();
void voiceStopPlayback();
void voiceTranscribe();
void voiceDelete();

VoiceScreen voiceScreen();
bool voiceBusy();
bool voiceOwnsFrame();
bool voiceConsumeDirty();
bool voiceConsumeExit();
bool voiceConsumeCardExit();
bool voiceConsumeCardEnter();

void voiceRender();
void voiceHandleKey(const KeyEvent& ev);

void voiceTick();

void voiceBackgroundTick();

void voiceFrameSettled();
const char* voiceHints();
