#ifndef MP3_PLAYER_H
#define MP3_PLAYER_H

#include <stdint.h>
#include "fatfs.h"

typedef enum {
  MP3P_OK = 0,
  MP3P_ERR_DECODER,
  MP3P_ERR_OPEN,
  MP3P_ERR_READ,
  MP3P_ERR_FORMAT,
  MP3P_ERR_I2S,
  MP3P_STOPPED,
  MP3P_SKIPPED
} mp3p_result_t;

mp3p_result_t MP3P_Init(void);
//mp3p_result_t MP3P_PlayFile(const TCHAR *path);

mp3p_result_t MP3P_PlayFolder(const TCHAR *dir, uint32_t startIndex, uint8_t loop);
uint32_t      MP3P_TrackCount(const TCHAR *dir);
int           MP3P_GetTrackPath(const TCHAR *dir, uint32_t index, TCHAR *out);
void MP3P_Tick(void);

void     MP3P_SetVolume(uint16_t vol);
//void     MP3P_Stop(void);
uint32_t MP3P_GetUnderruns(void);
uint32_t MP3P_GetCurrentIndex(void);    /* index of the track now playing */
uint32_t MP3P_GetElapsedSeconds(void);  /* seconds played in the current track */
uint32_t MP3P_GetDurationSeconds(void); /* estimated length of the current track */

//
//void MP3P_TogglePause(void);
//void MP3P_Next(void);
//void MP3P_Previous(void);

#endif
