# WeAct Studio Official Link
# taobao: weactstudio.taobao.com
# aliexpress: weactstudio.aliexpress.com
# github: github.com/WeActStudio
# gitee: gitee.com/WeAct-TC
# blog: www.weact-tc.cn

# ESP32-S31 自检 Demo：SD 卡测试结果用 WS2812 颜色指示（通过=绿，失败=红）
cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(test_demo)
