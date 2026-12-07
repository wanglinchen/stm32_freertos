#ifndef FML_AUDIO_H
#define FML_AUDIO_H

/*
 * 音频编解码功能层：把 bsl_wm8978 的寄存器事实摊成 /dev/audio 下的节点。
 *
 * 只回答三件事：这颗在不在（state）、R4 读回多少（audio-if，十六进制低字节）、
 * 复位+写+读回是否都成立（selftest）。
 *
 * 采样率、位宽、混音路由、音量、功放上电时序都不在这里——那属于"要听什么"，
 * 不是"总线通不通"。本层不开音频任务、不占 I2S/SAI，只做控制面。
 */

typedef struct fml_audio_dev *fml_audio_handle_t;

fml_audio_handle_t fml_audio_open(void);
int fml_audio_handle_init(fml_audio_handle_t self);
void fml_audio_register_node(void);
int fml_audio_selftest(void);

#endif /* FML_AUDIO_H */
