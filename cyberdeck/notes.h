#pragma once
#include <Arduino.h>
#include "config.h"
#include "keys.h"

void notesEnterNew();

void notesEnterExisting(int index);

void notesTick();

void notesRender();
void notesHandleKey(const KeyEvent& ev);

bool notesConsumeExit();

bool notesConsumeDeleted();

const char* notesHints();

bool notesSaving();

void notesListEnter();

void notesListRender();
void notesListHandleKey(const KeyEvent& ev);
const char* notesListHints();

int  notesListConsumeOpen();

bool notesListConsumeExit();
