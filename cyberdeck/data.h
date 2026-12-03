#pragma once
#include <Arduino.h>
#include "config.h"

struct DayForecast {
    char  label[10]  = {0};
    int   tMax       = 0;
    int   tMin       = 0;
    int   code       = 0;
    int   precipProb = 0;
    float windMax    = 0;
};

struct WeatherData {
    bool  valid        = false;
    int   tempToday    = 0;
    int   tempTodayMin = 0;
    int   tempYesterday= 0;
    int   tempNow      = 0;
    int   codeToday    = 0;
    int   precipProb   = 0;
    float precipSum    = 0;
    float windMax      = 0;

    int   uvIndexMax   = 0;
    char  sunrise[6]   = {0};
    char  sunset[6]    = {0};

    DayForecast next[WEATHER_FORECAST_DAYS];
};

struct TaskItem {
    String title;
    String timeLabel;
    int    minutes = 1440;

    int32_t dateNum = 0;

    char    day[14] = {0};
};

enum DataState : uint8_t {
    DATA_IDLE = 0,
    DATA_WIFI_WAIT,
    DATA_WEATHER,
    DATA_WEATHER_WAIT,
    DATA_TASKS,
    DATA_TASKS_WAIT,
    DATA_READY,
    DATA_ERROR
};

void dataRequestRefresh();

bool dataLoading();
void dataTick();

DataState dataState();
bool dataWeatherReady();

bool dataTasksFetched();
bool dataTodoistConfigured();
const char* dataStatusText();

const WeatherData& dataWeather();
int  dataTaskCount();
const TaskItem& dataTask(int index);

int  dataAgendaCount();
const TaskItem& dataAgenda(int index);

const char* dataWeatherAdvice();
