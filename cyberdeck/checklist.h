#pragma once
#include <Arduino.h>
#include "config.h"
#include "keys.h"

enum ChecklistScreen : uint8_t { CSCR_LISTS = 0, CSCR_ITEMS };

void checklistEnter();

void checklistRender();
void checklistHandleKey(const KeyEvent& ev);
const char* checklistHints();

bool checklistConsumeExit();

bool checklistSaving();

bool checklistEditing();
