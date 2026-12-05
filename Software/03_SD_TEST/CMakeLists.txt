# WeAct Studio Official Link
# taobao: weactstudio.taobao.com
# aliexpress: weactstudio.aliexpress.com
# github: github.com/WeActStudio
# gitee: gitee.com/WeAct-TC
# blog: www.weact-tc.cn

# ESP32-S31 SD 卡测试：SDMMC 4 位 + FATFS 挂载 / 读写校验 / 速度测试
cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(sd_test)
