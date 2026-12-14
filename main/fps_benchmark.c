#include "sdkconfig.h"
#if CONFIG_BRINGUP_FPS_BENCHMARK
#include <stdint.h>
#include <limits.h>
#include <stdio.h>
#include "esp_camera.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/lcd_cam_struct.h"
#include "board_pins.h"
#include "bringup_config.h"

/* Bench fixture: identical RGB565 QVGA buffers for all timing experiments.
 * These presets are candidates, not production guarantees. */
void fps_benchmark_run(void)
{
    camera_config_t c = {
        .pin_pwdn=CAM_PIN_PWDN, .pin_reset=CAM_PIN_RESET,
        .pin_xclk=CAM_PIN_XCLK, .pin_sccb_sda=CAM_PIN_SDA, .pin_sccb_scl=CAM_PIN_SCL,
        .pin_d0=CAM_PIN_D0, .pin_d1=CAM_PIN_D1, .pin_d2=CAM_PIN_D2, .pin_d3=CAM_PIN_D3,
        .pin_d4=CAM_PIN_D4, .pin_d5=CAM_PIN_D5, .pin_d6=CAM_PIN_D6, .pin_d7=CAM_PIN_D7,
        .pin_vsync=CAM_PIN_VSYNC, .pin_href=CAM_PIN_HREF, .pin_pclk=CAM_PIN_PCLK,
        .xclk_freq_hz=BRINGUP_CAMERA_XCLK_HZ, .ledc_timer=LEDC_TIMER_0,
        .ledc_channel=LEDC_CHANNEL_0, .pixel_format=PIXFORMAT_RGB565,
        .frame_size=FRAMESIZE_QVGA, .fb_count=2, .fb_location=CAMERA_FB_IN_PSRAM,
        .grab_mode=CAMERA_GRAB_WHEN_EMPTY, .jpeg_quality=12,
    };
    const struct { const char *name; unsigned pdiv; unsigned crop; unsigned hts; } profiles[] = {
        {"baseline",0,0,0}, {"full_sys53_p17",6,0,0},
        {"full_skip4_hts2300",4,0,2300},
        {"full_skip4_hts1600",4,0,1600},
        {"full_skip4_hts1150",4,0,1150},
    };
    /* USB console has time to reconnect after a flash/reset. */
    vTaskDelay(pdMS_TO_TICKS(3000));
    for (unsigned p=0; p<sizeof(profiles)/sizeof(profiles[0]); ++p) {
        esp_err_t err=esp_camera_init(&c);
        if (err!=ESP_OK) { ESP_LOGE("fpsbench","INIT_FAIL profile=%s err=%d",profiles[p].name,err); break; }
        sensor_t *s=esp_camera_sensor_get();
        if (!s || s->id.PID!=OV3660_PID) { esp_camera_deinit(); break; }
        int rc=0;
        if (profiles[p].pdiv) {
            /* XCLK nominal 160/6 MHz; prediv /2, multiplier 16 gives VCO
             * 213.333 MHz, PLL 213.333 MHz and SYSCLK 53.333 MHz.
             * REFIN 13.333 MHz and SYSCLK stay within datasheet limits. */
            s->xclk_freq_hz=160000000U/LCD_CAM.cam_ctrl.cam_clkm_div_num;
            rc=s->set_pll(s,0,16,1,0,2,profiles[p].crop==2?2:0,1,profiles[p].pdiv);
        }
        if (!rc && profiles[p].crop==1)
            rc=s->set_res_raw(s,384,288,1695,1259,8,2,1532,495,320,240,true,true);
        if (!rc && profiles[p].crop==2)
            rc=s->set_res_raw(s,704,528,1375,1019,8,2,892,255,320,240,true,true);
        if (!rc && profiles[p].hts) {
            rc=s->set_reg(s,0x3814,0xff,0x71) || s->set_reg(s,0x3815,0xff,0x71)
                || s->set_reg(s,0x380c,0xffff,profiles[p].hts)
                || s->set_reg(s,0x380e,0xffff,392);
        }
        ESP_LOGI("fpsbench","PROFILE name=%s rc=%d div=%u a=%u b=%u pll=%04x/%04x hts=%d vts=%d dma=%d",
            profiles[p].name,rc,(unsigned)LCD_CAM.cam_ctrl.cam_clkm_div_num,
            (unsigned)LCD_CAM.cam_ctrl.cam_clkm_div_a,(unsigned)LCD_CAM.cam_ctrl.cam_clkm_div_b,
            s->get_reg(s,0x303a,0xffff),s->get_reg(s,0x303c,0xffff),
            s->get_reg(s,0x380c,0xffff),s->get_reg(s,0x380e,0xffff),esp_camera_get_psram_mode());
        if (rc) { esp_camera_deinit(); continue; }
        unsigned warmup_bad=0;
        for (unsigned i=0;i<12;++i) {
            camera_fb_t *f=esp_camera_fb_get();
            if(f) esp_camera_fb_return(f);
            else if(++warmup_bad>=2) break;
        }
        if(warmup_bad>=2) {
            ESP_LOGE("fpsbench","REJECT name=%s reason=no_frames",profiles[p].name);
            esp_camera_deinit(); continue;
        }
        uint64_t start=esp_timer_get_time(), first=0,last=0,previous=0;
        unsigned valid=0,bad=0,nonmonotonic=0,changed=0,min_dt=UINT_MAX,max_dt=0;
        uint32_t prev_hash=0; unsigned sample_min=255,sample_max=0;
        while ((uint64_t)esp_timer_get_time()-start < 20000000ULL) {
            camera_fb_t *f=esp_camera_fb_get();
            if (!f) { ++bad; continue; }
            if (f->len!=320*240*2 || f->width!=320 || f->height!=240) { ++bad; esp_camera_fb_return(f); continue; }
            uint64_t ts=(uint64_t)f->timestamp.tv_sec*1000000+f->timestamp.tv_usec;
            if (!valid) first=ts;
            else if(ts<=previous) ++nonmonotonic;
            else { unsigned dt=ts-previous; if(dt<min_dt) min_dt=dt; if(dt>max_dt) max_dt=dt; }
            uint32_t hash=2166136261U;
            for(unsigned k=0;k<256;++k) { unsigned v=f->buf[(size_t)k*f->len/256]; hash=(hash^v)*16777619U; if(v<sample_min)sample_min=v; if(v>sample_max)sample_max=v; }
            if(valid && hash!=prev_hash) ++changed;
            prev_hash=hash; previous=last=ts; ++valid;
            esp_camera_fb_return(f);
        }
        uint64_t elapsed=esp_timer_get_time()-start;
        ESP_LOGI("fpsbench","RESULT name=%s valid=%u bad=%u elapsed_us=%llu fps=%.3f timestamp_fps=%.3f nonmonotonic=%u dt_min_us=%u dt_max_us=%u changed=%u sample_min=%u sample_max=%u",
            profiles[p].name,valid,bad,(unsigned long long)elapsed,valid*1000000.0/elapsed,
            last>first?(valid-1)*1000000.0/(last-first):0.0,nonmonotonic,min_dt,max_dt,changed,sample_min,sample_max);
        /* Only sensor-generated color bars leave the board, never scene images.
         * A sparse 80x60 RGB565 sample checks the transport and scaler visually. */
        if (s->set_colorbar(s,1)==0) {
            for(unsigned i=0;i<6;++i) { camera_fb_t *f=esp_camera_fb_get(); if(f)esp_camera_fb_return(f); }
            camera_fb_t *f=esp_camera_fb_get();
            if(f && f->len==153600) {
                static const char hex[]="0123456789abcdef";
                char row[321];
                for(unsigned y=0;y<60;++y) {
                    for(unsigned x=0;x<80;++x) {
                        size_t at=((size_t)y*4*320+x*4)*2;
                        for(unsigned b=0;b<2;++b) { unsigned v=f->buf[at+b]; row[x*4+b*2]=hex[v>>4]; row[x*4+b*2+1]=hex[v&15]; }
                    }
                    row[320]=0;
                    printf("PATTERN_ROW name=%s y=%u hex=%s\n",profiles[p].name,y,row);
                }
            }
            if(f)esp_camera_fb_return(f);
        }
        esp_camera_deinit();
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    ESP_LOGI("fpsbench","DONE");
}
#endif
