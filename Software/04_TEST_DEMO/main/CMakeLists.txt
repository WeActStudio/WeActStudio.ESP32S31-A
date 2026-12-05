# WeAct Studio Official Link
# taobao: weactstudio.taobao.com
# aliexpress: weactstudio.aliexpress.com
# github: github.com/WeActStudio
# gitee: gitee.com/WeAct-TC
# blog: www.weact-tc.cn

idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_driver_gpio esp_driver_rmt esp_timer
                                    esp_driver_sdmmc sdmmc fatfs vfs)
