# Embedded MP3 Player

![system](system.jpg)

This project is an embedded MP3 player running on an STM32F446RE using a microSD card for input, speakers for stereo audio output, a Sharp LS027B7DH01 Memory LCD for display output, buttons for user input and a rotary encoder for volume control.

See it here - https://youtu.be/gT_8NjtKBBQ

## Architecture Overview

The firmware is organized around FreeRTOS and follows a **strict single-task ownership model**. Each hardware peripheral, buffer, and mutable application state has one designated owner. This prevents concurrent access to shared resources and minimizes the need for synchronization.

Tasks communicate through FreeRTOS queues, task notifications, and a mutex-protected display state structure. Hardware peripherals and their associated resources are accessed exclusively by their owning tasks.

| Owner | Responsibilities | Exclusive Access To |
| :--- | :--- | :--- |
| **`PlayerTask`** | SD card and FatFs operations, Helix MP3 decoding, and audio streaming | I2S2 and DMA, `file`, decoder state, `audio[]`, `sdData[]` |
| **`UiTask`** | Button event handling, rotary encoder input (`TIM2`), menu and playback state machine, and track-list management | Cursor position, playback control flags, `trackName[]` |
| **`DisplayTask`** | Display rendering, U8g2 graphics operations, and scrolling animations | SPI1, U8g2 instance and framebuffer (12 KB), `TextWidget` instances, GUI animation state |
| **`WatchdogTask`** | System health supervision and hardware watchdog management | IWDG refresh operation and task health monitoring |

### Inter-Task Communication

- **Player ↔ UI:** Queues communicate playback commands and player status events.
- **UI → Display:** The UI publishes display updates through a shared `DisplayState` structure protected by a mutex. The display task is notified when an update is available.
- **Player → UI:** Playback status, track information, and SD card events are communicated through the UI event queue.
- **Application Tasks → Watchdog:** Heartbeat signals indicate that critical tasks are making expected progress. The watchdog supervisor refreshes the hardware IWDG only when the required health checks pass.

### Resource Ownership

The single-task ownership model means that tasks do not directly manipulate another task's resources. For example:

- `UiTask` never calls U8g2 functions or accesses the SPI peripheral.
- `DisplayTask` receives a snapshot of `DisplayState` rather than directly modifying UI state.
- `PlayerTask` exclusively manages FatFs operations, decoder state, and audio DMA.
- `WatchdogTask` monitors application health without directly controlling application peripherals.

This separation reduces race conditions, simplifies debugging, and makes the firmware easier to extend.

### Task Priorities & Stack Sizes

Priorities follow real-time deadlines—the tightest deadline gets the highest priority:

| Task | Priority | Stack | Wake Trigger | Role |
| :--- | :--- | :--- | :--- | :--- |
| `PlayerTask` | AboveNormal (32) | 8 KB | `playerQ`, DMA notify (5 ms timeout) | Mounts SD, decodes MP3s, feeds 26 ms audio half-buffers |
| `UiTask` | Normal (24) | 3 KB | `uiQ`, 100 ms timeout | Handles buttons, polls encoder, publishes view changes |
| `DisplayTask` | 2 (raw) | 4 KB | Notify, 5 ms scroll timeout | Copies `DisplayState` under lock, runs blocking SPI (~75 ms/frame) |
| `WatchdogTask` | Normal (24) | 512 B | Periodic (500 ms) | Supervises task health and refreshes the hardware IWDG when all critical tasks report healthy operation |

### Controls

| Input | Pin | Menu Mode | Playback Mode |
| :--- | :--- | :--- | :--- |
| **Play / Select** | `PC0` | Play highlighted track | Pause / Resume |
| **Prev / Up** | `PC1` | Move cursor up | Restart track (>3 s) or previous |
| **Next / Down** | `PC2` | Move cursor down | Next track |
| **Encoder Switch** | `PC3` | Mute / Unmute | Mute / Unmute |
| **Blue Button** | `PC13` | — | Stop and return to menu |
| **Volume Knob** | `PA0` / `PA1` (`TIM2`) | Volume 0–32 | Volume 0–32 |

---

## Hardware & Pinout

| Subsystem | Pins / Resource | Configuration | Notes |
| :--- | :--- | :--- | :--- |
| **System Clock** | HSE 8 MHz (ST-Link) | PLL M4 N180 P2 → **180 MHz** | APB1: 45 MHz, APB2: 90 MHz, CLK48: 45 MHz |
| **I2S2 (Audio)** | `PB12` WS, `PB13` CK, `PB15` SD | Master TX, Philips, 16-bit, 44.1 kHz default | PLLI2S M8 N429 R4 (107.25 MHz) |
| **I2S DMA** | `DMA1 Stream4` ch0 | Circular, halfword, **IRQ prio 5** | Double-buffered `audio[]` (2 × 2304 `int16_t`, 52 ms total) |
| **SDIO (Storage)** | `PC8` D0, `PB0` D1, `PB1` D2, `PC11` D3, `PB2` CK, `PD2` CMD | Starts 1-bit, BSP switches to 4-bit | 15 MHz clock (`45 / (1 + 2)`). Detect on `PA8` |
| **SD DMA** | `DMA2 Stream3` RX / `Stream6` TX ch4 | FIFO + 4-beat burst, word size, **IRQ prio 6** | Requires 4-byte aligned buffers |
| **SPI1 (Display)** | `PA5` SCK, `PA7` MOSI | 1.406 MHz, mode 0, TX-only | Sharp LS027B7DH01 (400×240 monochrome) |
| **Display Control** | `PA6` CS (active high), `PA9` DISP | GPIO | Sharp memory LCD uses active-high CS |
| **EXTCOMIN** | `PC7` (`TIM3 CH2`) | 1 Hz, 50% PWM | Hardware polarity toggle to prevent LCD pixel degradation |
| **Encoder** | `PA0` / `PA1` (`TIM2`) | Hardware encoder mode, 32-bit | Polled every UI cycle (no interrupts) |
| **Buttons** | `PC0`–`PC3`, `PC13` | EXTI falling edge | 200 ms per-button software debounce in ISR |
| **HAL Timebase** | `TIM6` | **IRQ prio 15** | SysTick is reserved for FreeRTOS |

---

## Audio & Storage Pipeline

1. **Mount & Ready:** `PlayerTask` runs first after `osKernelStart()`, calls `f_mount(..., 1)`, initializes the Helix decoder (`MP3P_Init()`), and posts `EV_PLAYER_READY` to `uiQ`.
2. **Track Scan:** On `EV_PLAYER_READY`, `UiTask` scans the SD card once into `trackName[]` (up to 48 tracks, read-only thereafter so `DisplayTask` can safely hold pointers into it).
3. **File Setup (`MP3P_PlayFile`):** Opens the MP3, runs `skip_id3_tag()` to jump past metadata/album art, pre-fills **both halves** of `audio[]` via Helix, and starts circular I2S DMA.
4. **Streaming Loop:**
   * Raw MP3 bytes are read into `sdData[]` (8 KB) in multiples of 512 bytes whenever `< 2 KB` remain.
   * `decode_next_frame()` decodes into `frame[]` (2,304 `int16_t` samples), expanding mono files to stereo in place.
   * `fill_half()` scales volume (`sample * vol >> 8`) and writes into whichever half of `audio[]` is free.
   * When DMA completes a half (~26 ms), the ISR sets a bit in `freeHalves` and wakes `PlayerTask` via `vTaskNotifyGiveFromISR()`.
   * **Pause & EOF:** Instead of stopping I2S (which causes pops/clicks), silence is fed into free halves while DMA keeps running.

---

## Memory Layout

The STM32F4's 128 KB SRAM is shared between static allocations (~69 KB) and **two separate heaps**:
* **FreeRTOS `heap_4` (24 KB):** Task stacks, queues, mutexes, and FatFS long-file-name buffers (`_USE_LFN = 3`).
* **Newlib `_sbrk` (~20+ KB):** Used once by Helix's `MP3InitDecoder()` via `malloc`.
* **Key Static Buffers:** `u8g2` frame buffer (12 KB), `audio[]` (9 KB), `sdData[]` (8 KB), `frame[]` (4.6 KB), `trackName[]` (3.8 KB).

---

## Challenges

We ran into some CubeMX setup errors when trying to set up 4-bit SDIO wide bus for the microSD reading. Initializing the SDIO bus as 4-bit from the start does not work because all SD cards must be recognized using 1-bit at the start. To get around this, `MX_SDIO_SD_Init()` configures the SDIO peripheral handle for 1-bit wide bus, then the `BSP_SD_Init()` calls `HAL_SD_ConfigWideBusOperation(&hsd, SDIO_BUS_WIDE_4B)` to switch the STM32 SDIO peripheral to 4-bit mode.

The audio decoding also proved to be a significant challenge. There were not many available resources in the specific architecture we wanted to use. We found the [libhelix-mp3](https://github.com/ultraembedded/libhelix-mp3) library that contained mp3 decoding. However, integrating this was a challenge, the `assembly.h` file contained a lot of functions that were incompatible and worked only with ARM architecture. We used Claude to debug this, and implemented the suggested fix of defining the decoder's math helpers (MULSHIFT32, MADD64, CLZ, …) in plain C, and changing the optimization of the comipler to -O2, so that GCC turns them into single Cortex-M4 instructions like SMULL, SMLAL and CLZ.

Interfacing with the display in the first place was also challenging. Documentation for the display's flex cable was poorly made, with the pinout direction indicator being barely legible, so at first the display wiring was inverted. Additionally chosen monochrome display driver was written for Arduino, and had to be manually ported to STM32 HAL.

When integrating, the first challenge we ran into was a mismatch on the SPI1 clock which was initialized at 45 MHz, but resulted in salt and pepper noise on the display which runs at 1.4 MHz. After we solved this issue, we still got a plain black screen on our display. This turned out to be an issue with differing CubeMX setups - the BSP selection on one of our CubeMX environments had created a pin conflict with the SPI1 peripheral to the display.

## AI Usage
Since this project required a lot of interfacing with various external libraries and specfic software for both the audio decoding and the display, Claude and ChatGPT were used extensively for drafting code, debugging and large scale edits. 