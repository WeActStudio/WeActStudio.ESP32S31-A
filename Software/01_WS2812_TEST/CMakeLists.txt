# WeAct Studio Official Link
# taobao: weactstudio.taobao.com
# aliexpress: weactstudio.aliexpress.com
# github: github.com/WeActStudio
# gitee: gitee.com/WeAct-TC
# blog: www.weact-tc.cn

# ESP32-S31 WS2812 彩虹渐变 + 按键暂停 Demo
cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(ws2812_test)
