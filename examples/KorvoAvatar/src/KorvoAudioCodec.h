#pragma once
// Explicit ES8389 software profile, not a physical-board certification.
// The caller owns PA, I2S creation/deletion, the worker and the shared I2C bus.
// Stop the writer and lower PA BEFORE end(). Never call from a game tick/ISR.
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP32)
#include <driver/i2s_std.h>
#include "audio_codec/include/esp_codec_dev.h"
#include "audio_codec/include/esp_codec_dev_defaults.h"
#include "audio_codec/device/include/es8389_codec.h"

namespace game_audio {
class Codec {
  const audio_codec_ctrl_if_t *control_=nullptr;
  const audio_codec_gpio_if_t *gpio_=nullptr;
  const audio_codec_data_if_t *data_=nullptr;
  const audio_codec_if_t *codec_=nullptr;
  esp_codec_dev_handle_t device_=nullptr;
  void *borrowedI2c_=nullptr;i2s_chan_handle_t borrowedTx_=nullptr;
  uint32_t rate_=0,driverBclk_=0;int port_=-1,lastCode_=0;bool ready_=false;
  const char *error_="audio codec not initialized";
  bool reject(const char *message,int code){error_=message;lastCode_=code;return false;}
  bool fail(const char *message,int code){end();return reject(message,code);}
  static bool formatMatches(const i2s_chan_info_t &info,uint32_t rate,int port){
    if(info.id!=port||info.dir!=I2S_DIR_TX||info.role!=I2S_ROLE_MASTER||info.mode!=I2S_COMM_MODE_STD||!info.mode_cfg)return false;
    const auto &format=*static_cast<const i2s_std_config_t*>(info.mode_cfg);
    const auto &slot=format.slot_cfg;
    const bool slot16=slot.slot_bit_width==I2S_SLOT_BIT_WIDTH_16BIT||slot.slot_bit_width==I2S_SLOT_BIT_WIDTH_AUTO;
    return format.clk_cfg.sample_rate_hz==rate&&slot.data_bit_width==I2S_DATA_BIT_WIDTH_16BIT&&slot16&&slot.slot_mode==I2S_SLOT_MODE_STEREO
      &&slot.slot_mask==I2S_STD_SLOT_BOTH&&slot.ws_width==16&&slot.bit_shift
      &&int(format.gpio_cfg.mclk)==-1&&int(format.gpio_cfg.bclk)==3&&int(format.gpio_cfg.ws)==4&&int(format.gpio_cfg.dout)==5
      &&info.bclk_hz==rate*32;
  }
public:
  Codec()=default;Codec(const Codec&)=delete;Codec&operator=(const Codec&)=delete;
  ~Codec(){end();}
  bool ready()const{return ready_;}
  const char *error()const{return error_;}
  int errorCode()const{return lastCode_;}
  uint32_t sampleRate()const{return rate_;}
  uint32_t driverBclkHz()const{return driverBclk_;}
  bool begin(void *borrowedI2c,i2s_chan_handle_t tx,uint32_t rate,int port=1){
    // 16bit/no_dac_ref=true uses ratio32: 512kHz@16k or1536kHz@48k.
    // Both are present in the fixed1.6.2 coefficient table; 22.05k is not.
    if(!borrowedI2c||!tx||port<0||port>1||(rate!=16000&&rate!=48000))return reject("unsupported or incomplete ES8389 profile",ESP_CODEC_DEV_INVALID_ARG);
    i2s_chan_info_t info{};const int inspect=i2s_channel_get_info(tx,&info);
    if(inspect!=ESP_OK||!formatMatches(info,rate,port))return reject("I2S must be Korvo Philips stereo16/no-MCLK at32Fs",inspect==ESP_OK?ESP_CODEC_DEV_NOT_SUPPORT:inspect);
    if(ready_&&borrowedI2c_==borrowedI2c&&borrowedTx_==tx&&rate_==rate&&port_==port)return true;
    end();borrowedI2c_=borrowedI2c;borrowedTx_=tx;rate_=rate;port_=port;driverBclk_=info.bclk_hz;
    audio_codec_i2c_cfg_t controlConfig{};controlConfig.port=0;controlConfig.addr=ES8389_CODEC_DEFAULT_ADDR;controlConfig.bus_handle=borrowedI2c;controlConfig.clock_speed_hz=100000;
    control_=audio_codec_new_i2c_ctrl(&controlConfig);if(!control_)return fail("ES8389 borrowed I2C device creation failed",ESP_CODEC_DEV_DRV_ERR);
    gpio_=audio_codec_new_gpio();if(!gpio_)return fail("ES8389 GPIO interface allocation failed",ESP_CODEC_DEV_NO_MEM);
    audio_codec_i2s_cfg_t dataConfig{};dataConfig.port=uint8_t(port);dataConfig.tx_handle=tx;
    data_=audio_codec_new_i2s_data(&dataConfig);if(!data_)return fail("ES8389 borrowed I2S interface creation failed",ESP_CODEC_DEV_DRV_ERR);
    es8389_codec_cfg_t hardware{};hardware.ctrl_if=control_;hardware.gpio_if=gpio_;hardware.codec_mode=ESP_CODEC_DEV_WORK_MODE_DAC;
    hardware.pa_pin=-1;hardware.pa_reverted=false;hardware.master_mode=false;hardware.use_mclk=false;hardware.no_dac_ref=true;
    hardware.hw_gain.pa_voltage=5.0;hardware.hw_gain.codec_dac_voltage=3.3;
    codec_=es8389_codec_new(&hardware);if(!codec_)return fail("ES8389 control/register initialization failed",ESP_CODEC_DEV_DRV_ERR);
    esp_codec_dev_cfg_t deviceConfig{};deviceConfig.dev_type=ESP_CODEC_DEV_TYPE_OUT;deviceConfig.codec_if=codec_;deviceConfig.data_if=data_;
    device_=esp_codec_dev_new(&deviceConfig);if(!device_)return fail("ES8389 device allocation failed",ESP_CODEC_DEV_NO_MEM);
    esp_codec_dev_sample_info_t format{};format.sample_rate=rate;format.channel=2;format.channel_mask=3;format.bits_per_sample=16;format.mclk_multiple=256;
    int result=esp_codec_dev_open(device_,&format);if(result!=ESP_CODEC_DEV_OK)return fail("ES8389 sample/transport format initialization failed",result);
    i2s_chan_info_t configured{};result=i2s_channel_get_info(tx,&configured);
    if(result!=ESP_OK||!formatMatches(configured,rate,port))return fail("codec changed the required stereo16/32Fs transport",result==ESP_OK?ESP_CODEC_DEV_NOT_SUPPORT:result);
    driverBclk_=configured.bclk_hz;
    result=esp_codec_dev_set_out_mute(device_,true);if(result!=ESP_CODEC_DEV_OK)return fail("ES8389 initial mute failed",result);
    result=esp_codec_dev_set_out_vol(device_,0);if(result!=ESP_CODEC_DEV_OK)return fail("ES8389 initial volume failed",result);
    // Remain muted at zero volume until the parent has prefilled PCM and
    // explicitly sets volume/unmutes, then chooses whether to enable its PA.
    ready_=true;error_="";lastCode_=ESP_CODEC_DEV_OK;return true;
  }
  bool setVolume(int volume){
    if(!ready_||volume<0||volume>100)return reject("codec not ready or invalid volume",ESP_CODEC_DEV_INVALID_ARG);
    const int result=esp_codec_dev_set_out_vol(device_,volume);if(result!=ESP_CODEC_DEV_OK)return reject("ES8389 volume write failed",result);error_="";lastCode_=ESP_CODEC_DEV_OK;return true;
  }
  bool mute(bool muted){
    if(!ready_)return reject("codec not ready",ESP_CODEC_DEV_WRONG_STATE);
    const int result=esp_codec_dev_set_out_mute(device_,muted);if(result!=ESP_CODEC_DEV_OK)return reject("ES8389 mute write failed",result);error_="";lastCode_=ESP_CODEC_DEV_OK;return true;
  }
  void end(){
    ready_=false;
    if(device_){esp_codec_dev_set_out_mute(device_,true);esp_codec_dev_delete(device_);device_=nullptr;}
    if(codec_){audio_codec_delete_codec_if(codec_);codec_=nullptr;}
    if(data_){audio_codec_delete_data_if(data_);data_=nullptr;}
    if(control_){audio_codec_delete_ctrl_if(control_);control_=nullptr;}
    if(gpio_){audio_codec_delete_gpio_if(gpio_);gpio_=nullptr;}
    // The component may disable the borrowed TX on close, but never deletes
    // that channel or its creator's I2C bus. The parent performs final teardown.
    borrowedI2c_=nullptr;borrowedTx_=nullptr;rate_=driverBclk_=0;port_=-1;
  }
};
} // namespace game_audio
#endif
