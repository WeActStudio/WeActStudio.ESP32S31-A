# WeAct Studio Official Link
# taobao: weactstudio.taobao.com
# aliexpress: weactstudio.aliexpress.com
# github: github.com/WeActStudio
# gitee: gitee.com/WeAct-TC
# blog: www.weact-tc.cn

# ESP32-S31 UART0 测试：串口持续输出 "WeAct Test"，收到数据时 WS2812 换色
cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(uart_test)
