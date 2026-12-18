#include "mp3_player.h"
#include "main.h"
#include "mp3dec.h"
#include <string.h>

extern I2S_HandleTypeDef hi2s2;
#define I2S_HANDLE        (&hi2s2)

#define SD_BUF_SIZE       8192
#define SD_REFILL_BELOW   2048
#define HALF_SIZE         2304
#define MAX_PATH          300
#define RESTART_AFTER_S   3

static uint8_t sdData[SD_BUF_SIZE] __attribute__((aligned(4)));
static int16_t audio[2 * HALF_SIZE] __attribute__((aligned(4)));
static int16_t frame[HALF_SIZE]     __attribute__((aligned(4)));

static HMP3Decoder  decoder;
static MP3FrameInfo info;
static FIL          file;
static uint8_t     *mp3Ptr;
static int          mp3Bytes;
static uint8_t      fileEnded;
static uint32_t     frameUsed, frameLen;
static uint32_t     i2sRate;
static uint32_t     positionSamples;
static TaskHandle_t playerTask = NULL;

static volatile uint8_t  freeHalves;
static volatile uint8_t  stopRequested;
static volatile uint8_t  paused;
static volatile int8_t   navRequest;
static volatile uint16_t volume = 256;
static volatile uint32_t underruns;
static volatile uint32_t currentIndex;
static volatile uint32_t durationSeconds;

static void notify_player(void)
{
	// wakes up the player task when the DMA interrupt occurs
  BaseType_t woken = pdFALSE; // checks if a higher priority task was woken
  vTaskNotifyGiveFromISR(playerTask, &woken); // notifies the player task from  the isr
  portYIELD_FROM_ISR(woken);
}

void HAL_I2S_TxHalfCpltCallback(I2S_HandleTypeDef *h)
{
	if (h == I2S_HANDLE)
	{
		freeHalves |= 1; notify_player();
	}
}
void HAL_I2S_TxCpltCallback(I2S_HandleTypeDef *h)
{
	if (h == I2S_HANDLE)
	{
		freeHalves |= 2; notify_player();
	}
}

static int read_more(void)
{
	// reads the data from the sd card to the buffer
  if (fileEnded) return 0; // if at end return 0

  int start = (-mp3Bytes) & 3; // calculates number of bytes needed to align the next data position
  memmove(&sdData[start], mp3Ptr, mp3Bytes); // moves the remaining mp3 bytes to the beginning of the buffer
  mp3Ptr = &sdData[start];

  UINT want = (SD_BUF_SIZE - start - mp3Bytes) & ~511u; // checks how much space is left
  UINT got  = 0;
  if (want == 0) return 0;
  if (f_read(&file, mp3Ptr + mp3Bytes, want, &got) != FR_OK) return -1;

  mp3Bytes += got;
  if (got < want) fileEnded = 1;
  return 0;
}

static FRESULT skip_id3_tag(void)
{
	// skips the metadata in an mp3 file
  uint8_t h[10];
  UINT got = 0;
  FRESULT res = f_read(&file, h, 10, &got);
  if (res != FR_OK) return res;

  if (got < 10 || memcmp(h, "ID3", 3) != 0)
    return f_lseek(&file, 0);

  uint32_t size = (h[6] & 0x7F) << 21 | (h[7] & 0x7F) << 14 | (h[8] & 0x7F) << 7 | (h[9] & 0x7F);
  size += 10;
  if (h[5] & 0x10) size += 10;
  return f_lseek(&file, size);
}

static int decode_next_frame(void)
{
  while (1) {
    if (mp3Bytes < SD_REFILL_BELOW && read_more() < 0) return -1;
    if (mp3Bytes <= 0) return 0;

    int offset = MP3FindSyncWord(mp3Ptr, mp3Bytes);  // all mp3 frames begin with a synchronization word
    if (offset < 0) {
      if (fileEnded) return 0;
      if (mp3Bytes > 3) { mp3Ptr += mp3Bytes - 3; mp3Bytes = 3; }
      if (read_more() < 0) return -1;
      continue;
    }
    mp3Ptr   += offset;
    mp3Bytes -= offset;

    int err = MP3Decode(decoder, &mp3Ptr, &mp3Bytes, frame, 0);

    if (err == ERR_MP3_NONE) {
      MP3GetLastFrameInfo(decoder, &info);
      int n = info.outputSamps;
      // because we wanted to play on 2 speakers, we split mono audio
      if (info.nChans == 1) {
        for (int i = n - 1; i >= 0; i--) frame[2 * i] = frame[2 * i + 1] = frame[i];
        n *= 2;
      }
      return n;
    }

    if (err == ERR_MP3_INDATA_UNDERFLOW) {
      if (fileEnded) return 0;
      if (read_more() < 0) return -1;
    } else if (err != ERR_MP3_MAINDATA_UNDERFLOW) {
      mp3Ptr++;
      mp3Bytes--;
    }
  }
}

static int fill_half(int16_t *half)
{
  uint32_t filled = 0;

  while (filled < HALF_SIZE) {
    if (frameUsed == frameLen) {
      int n = decode_next_frame();
      if (n < 0) return -1;
      if (n == 0) break;
      frameLen  = n;
      frameUsed = 0;
    }
    uint32_t count = frameLen - frameUsed;
    if (count > HALF_SIZE - filled) count = HALF_SIZE - filled;
    memcpy(&half[filled], &frame[frameUsed], count * sizeof(int16_t));
    frameUsed += count;
    filled    += count;
  }

  positionSamples += filled / 2;

  uint16_t vol = volume;
  if (vol < 256)
    for (uint32_t i = 0; i < filled; i++) half[i] = (int16_t)((half[i] * vol) >> 8);

  memset(&half[filled], 0, (HALF_SIZE - filled) * sizeof(int16_t));
  return (int)filled;
}

static HAL_StatusTypeDef start_i2s(uint32_t rate)
{
  if (rate != i2sRate) {
    HAL_I2S_DeInit(I2S_HANDLE);
    I2S_HANDLE->Init.AudioFreq = rate;
    if (HAL_I2S_Init(I2S_HANDLE) != HAL_OK) return HAL_ERROR;
    i2sRate = rate;
  }
  freeHalves = 0;
  return HAL_I2S_Transmit_DMA(I2S_HANDLE, (uint16_t *)audio, 2 * HALF_SIZE);
}

static int is_mp3(const char *name)
{
  size_t len = strlen(name);
  if (len < 5 || strncmp(name, "._", 2) == 0) return 0;
  const char *ext = name + len - 4;
  return ext[0] == '.' && (ext[1] | 0x20) == 'm' && (ext[2] | 0x20) == 'p' && ext[3] == '3';
}

static int make_path(const TCHAR *dir, const TCHAR *name, TCHAR *out)
{
  size_t dl = strlen(dir), nl = strlen(name);
  int slash = dl > 0 && dir[dl - 1] != '/' && dir[dl - 1] != ':';
  if (dl + slash + nl + 1 > MAX_PATH) return 0;
  memcpy(out, dir, dl);
  if (slash) out[dl] = '/';
  memcpy(out + dl + slash, name, nl + 1);
  return 1;
}

static int scan_folder(const TCHAR *dir, int want, TCHAR *out)
{
  static DIR     folder;
  static FILINFO entry;
  int count = 0;

  if (f_opendir(&folder, dir) != FR_OK) return -1;
  while (f_readdir(&folder, &entry) == FR_OK && entry.fname[0] != 0) {
    if ((entry.fattrib & (AM_DIR | AM_HID | AM_SYS)) || !is_mp3(entry.fname)) continue;
    if (count == want) {
      int ok = make_path(dir, entry.fname, out);
      f_closedir(&folder);
      return ok;
    }
    count++;
  }
  f_closedir(&folder);
  return count;
}

static int8_t take_nav(void)
{
  __disable_irq();
  int8_t n = navRequest;
  navRequest = 0;
  __enable_irq();
  return n;
}

mp3p_result_t MP3P_PlayFile(const TCHAR *path)
{
	playerTask = xTaskGetCurrentTaskHandle();
  mp3p_result_t result = MP3P_OK;
  uint8_t playing = 0;
  int first, second;

  if (!decoder) return MP3P_ERR_DECODER;
  if (f_open(&file, path, FA_READ) != FR_OK) return MP3P_ERR_OPEN;

  mp3Ptr = sdData;  mp3Bytes = 0;  fileEnded = 0;
  frameUsed = frameLen = 0;
  positionSamples = 0;

  if (skip_id3_tag() != FR_OK)            { result = MP3P_ERR_READ;   goto finish; }

  first = fill_half(&audio[0]);
  if (first < 0)                          { result = MP3P_ERR_READ;   goto finish; }
  if (first == 0)                         { result = MP3P_ERR_FORMAT; goto finish; }
  second = fill_half(&audio[HALF_SIZE]);
  if (second < 0)                         { result = MP3P_ERR_READ;   goto finish; }
  /* info is valid now. Duration estimate: file bits / bitrate (bits per second). */
  durationSeconds = (info.bitrate > 0)
      ? (uint32_t)(((uint64_t)f_size(&file) * 8u) / (uint32_t)info.bitrate)
      : 0;

  if (start_i2s(info.samprate) != HAL_OK) { result = MP3P_ERR_I2S;    goto finish; }
  playing = 1;

  uint8_t outOfData = (second < HALF_SIZE);
  uint8_t halvesToFinish = 2;

  while (halvesToFinish > 0) {
    player_msg_t m;
    while (xQueueReceive(playerQ, &m, 0) == pdTRUE) {
      switch (m.cmd) {
        case CMD_PAUSE: paused = !paused; break;
        case CMD_NEXT:  paused = 0; navRequest = 1;  break;
        case CMD_PREV:  paused = 0; navRequest = -1; break;
        case CMD_STOP:  stopRequested = 1;           break;
        default: break;
      }
    }
    if (stopRequested) { result = MP3P_STOPPED; break; }
    if (navRequest)    { result = MP3P_SKIPPED; break; }

    taskENTER_CRITICAL();
    uint8_t ready = freeHalves;
    freeHalves = 0;
    taskEXIT_CRITICAL();

    if (ready == 0) {                      /* nothing to refill: sleep until DMA or 5 ms */
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5));
      continue;
    }
    if (ready == 3 && !paused) underruns++;

    for (uint32_t h = 0; h < 2 && halvesToFinish > 0; h++) {
      if (!(ready & (1u << h))) continue;
      int16_t *half = &audio[h * HALF_SIZE];

      if (paused || outOfData) {
        memset(half, 0, HALF_SIZE * sizeof(int16_t));
        if (!paused) halvesToFinish--;
        continue;
      }

      int n = fill_half(half);
      if (n < 0) { result = MP3P_ERR_READ; goto finish; }
      if (n < HALF_SIZE) outOfData = 1;
    }
  }

finish:
  if (playing) HAL_I2S_DMAStop(I2S_HANDLE);
  f_close(&file);
  return result;
}

mp3p_result_t MP3P_Init(void)
{
  if (!decoder) decoder = MP3InitDecoder();
  if (!decoder) return MP3P_ERR_DECODER;
  i2sRate = I2S_HANDLE->Init.AudioFreq;
  return MP3P_OK;
}

void MP3P_SetVolume(uint16_t vol) { volume = vol > 256 ? 256 : vol; }
//void MP3P_Stop(void)              { stopRequested = 1; }
uint32_t MP3P_GetUnderruns(void)  { return underruns; }
uint32_t MP3P_GetCurrentIndex(void)   { return currentIndex; }
uint32_t MP3P_GetDurationSeconds(void){ return durationSeconds; }
uint32_t MP3P_GetElapsedSeconds(void)
{
  return i2sRate ? positionSamples / i2sRate : 0;   /* positionSamples = frames played */
}
//void MP3P_TogglePause(void) { paused = !paused; }
//void MP3P_Next(void)        { paused = 0; navRequest = 1; }
//void MP3P_Previous(void)    { paused = 0; navRequest = -1; }

mp3p_result_t MP3P_PlayFolder(const TCHAR *dir, uint32_t startIndex, uint8_t loop)
{
  static TCHAR path[MAX_PATH];

  stopRequested = 0;
  navRequest    = 0;
  paused        = 0;

  int total = scan_folder(dir, -1, NULL);
  if (total <= 0) return MP3P_ERR_OPEN;

  int index = (int)startIndex;
  while (1) {
    if (HAL_GPIO_ReadPin(SD_DETECT_GPIO_Port, SD_DETECT_Pin) == GPIO_PIN_RESET) {
    	return MP3P_ERR_READ;
	}

	if (stopRequested) return MP3P_STOPPED;

    if (index >= total) {
      if (!loop) return MP3P_OK;
      total = scan_folder(dir, -1, NULL);
      if (total <= 0) return MP3P_ERR_OPEN;
      index = 0;
    }
    if (index < 0) index = total - 1;

    if (scan_folder(dir, index, path) != 1) return MP3P_ERR_OPEN;
    currentIndex = (uint32_t)index;
    mp3p_result_t r = MP3P_PlayFile(path);
    if (r == MP3P_STOPPED) return r;

    if (r == MP3P_SKIPPED) {
      int8_t nav = take_nav();
      int restart = (nav < 0) && (positionSamples > (uint32_t)RESTART_AFTER_S * i2sRate);
      if (!restart) index += nav;
    } else {
      index++;
    }
  }
}

uint32_t MP3P_TrackCount(const TCHAR *dir)
{
  int n = scan_folder(dir, -1, NULL);
  return n > 0 ? (uint32_t)n : 0;
}

int MP3P_GetTrackPath(const TCHAR *dir, uint32_t index, TCHAR *out)
{
  return scan_folder(dir, (int)index, out) == 1;
}
//__attribute__((weak)) void MP3P_Tick(void) {}
