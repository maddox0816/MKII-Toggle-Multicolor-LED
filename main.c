#include <ti/devices/msp/msp.h>
#include <string.h>

#include "../../LP_MSPM0G3507/bsp.h"
#include "../../LP_MSPM0G3507/timer.h"
#include "../../LP_MSPM0G3507/mspm0g350x_int.h"
#include "../../LP_MSPM0G3507/tone_pitch.h"
#include "../../LP_MSPM0G3507/LCD.h"
#include "uva_background.h"

// Buzzer tone settings
#define TONE_FREQUENCY  NOTE_A4         
#define PWM_PRESCALE    31              // 32 MHz 
#define PWM_TIMER       TIMA1

// Beep timing (Timer G8 interrupt)
#define DELAY_TIMER     TIMG8
#define DELAY_PRESCALE  31             
#define BEEP_TIME_US    500000         

typedef struct {
    uint32_t frequency;   // Hz 0 means silence
    uint32_t durationMs;  // Duration in milliseconds
} Note;

//The good ol song 
// https://explore.lib.virginia.edu/files/original/1e02350685788c895fdd49c775a44b47.jpg
#define TEMPO_BPM          100U
#define QUARTER_MS         (60000U / TEMPO_BPM)
#define EIGHTH_MS          (QUARTER_MS / 2U)
#define DOTTED_QUARTER_MS  (QUARTER_MS + EIGHTH_MS)
#define HALF_MS            (2U * QUARTER_MS)
#define DOTTED_HALF_MS     (3U * QUARTER_MS)

const Note melody[] = {
    //line 1
    {NOTE_D4, QUARTER_MS},
    {NOTE_G4, DOTTED_QUARTER_MS}, {NOTE_G4, EIGHTH_MS},
    {NOTE_G4, QUARTER_MS},        {NOTE_B4, QUARTER_MS},
    {NOTE_A4, DOTTED_QUARTER_MS}, {NOTE_G4, EIGHTH_MS},
    {NOTE_A4, QUARTER_MS},        {NOTE_B4, QUARTER_MS},
    {NOTE_G4, EIGHTH_MS},         {NOTE_G4, DOTTED_QUARTER_MS},
    {NOTE_B4, QUARTER_MS},        {NOTE_D5, QUARTER_MS},
    {NOTE_E5, DOTTED_HALF_MS},

    //line 2
    {NOTE_E5, QUARTER_MS},
    {NOTE_D5, DOTTED_QUARTER_MS}, {NOTE_B4, EIGHTH_MS},
    {NOTE_B4, QUARTER_MS},        {NOTE_G4, QUARTER_MS},
    {NOTE_A4, DOTTED_QUARTER_MS}, {NOTE_G4, EIGHTH_MS},
    {NOTE_A4, QUARTER_MS},        {NOTE_B4, QUARTER_MS},
    {NOTE_G4, DOTTED_QUARTER_MS}, {NOTE_E4, EIGHTH_MS},
    {NOTE_E4, QUARTER_MS},        {NOTE_D4, QUARTER_MS},
    {NOTE_G4, HALF_MS},          {0, QUARTER_MS},

    //line 3
    {NOTE_E5, QUARTER_MS},
    {NOTE_D5, DOTTED_QUARTER_MS}, {NOTE_B4, EIGHTH_MS},
    {NOTE_B4, DOTTED_QUARTER_MS}, {NOTE_G4, EIGHTH_MS},
    {NOTE_A4, DOTTED_QUARTER_MS}, {NOTE_G4, EIGHTH_MS},
    {NOTE_A4, QUARTER_MS},        {NOTE_E5, QUARTER_MS},
    {NOTE_D5, DOTTED_QUARTER_MS}, {NOTE_B4, EIGHTH_MS},
    {NOTE_B4, DOTTED_QUARTER_MS}, {NOTE_D5, EIGHTH_MS},
    {NOTE_E5, DOTTED_HALF_MS},

    //line 4
    {NOTE_E5, QUARTER_MS},
    {NOTE_D5, DOTTED_QUARTER_MS}, {NOTE_B4, EIGHTH_MS},
    {NOTE_B4, QUARTER_MS},        {NOTE_G4, QUARTER_MS},
    {NOTE_A4, DOTTED_QUARTER_MS}, {NOTE_G4, EIGHTH_MS},
    {NOTE_A4, QUARTER_MS},        {NOTE_B4, EIGHTH_MS},
    {NOTE_B4, EIGHTH_MS},
    {NOTE_G4, DOTTED_QUARTER_MS}, {NOTE_E4, EIGHTH_MS},
    {NOTE_E4, QUARTER_MS},        {NOTE_D4, QUARTER_MS},
    {NOTE_G4, DOTTED_HALF_MS}
};

#define MELODY_LENGTH (sizeof(melody) / sizeof(melody[0]))

//match to each note
char lyrics[][21] = {
    //line 1
    "The", "good", "old", "song", "of", "Wah-", "hoo-", "wah",
    "we'll", "sing", "it", "o'er", "and", "o'er",
    //line 2
    "It", "cheers", "our", "hearts", "and", "warms", "our", "blood",
    "to", "hear", "them", "shout", "and", "roar", "",
    //line 3
    "We", "come", "from", "old", "Vir-", "gin-", "i-", "a",
    "where", "all", "is", "bright", "and", "gay",
    //line 4
    "Let's", "all", "join", "hands", "and", "give", "a", "yell",
    "for", "the", "dear", "old", "U-", "V-", "a."
};


// // Global variable for Timer G8 interrupt callback function.
// Callback_s TimerG8 = {(void *) 0, TimerG8CallbackFunction};

// Timer G8 used for the beep on/off timing.
Timer_ClockConfig DelayTimerClockConfig =
{
 .clockSel = GPTIMER_CLKSEL_BUSCLK_SEL_ENABLE,
 .divideRatio = GPTIMER_CLKDIV_RATIO_DIV_BY_1,
 .prescale = DELAY_PRESCALE
};

Timer_TimerConfig DelayTimerConfig =
{
 .period = 0,
 .timerMode = (GPTIMER_CTRCTL_CM_DOWN | GPTIMER_CTRCTL_REPEAT_REPEAT_1)
};

Timer_InterruptConfig DelayTimerInterruptConfig =
{
 .imask = GPTIMER_CPU_INT_IMASK_Z_SET,
 .priority = 1,
 .IRQnum = TIMG8_INT_IRQn
};

// Timer A1 drives the MKII buzzer
Timer_ClockConfig PWMTimerClockConfig =
{
 .clockSel = GPTIMER_CLKSEL_BUSCLK_SEL_ENABLE,
 .divideRatio = GPTIMER_CLKDIV_RATIO_DIV_BY_1,
 .prescale = PWM_PRESCALE
};

Timer_TimerConfig PWMTimerConfig =
{
 .period = 0,
 .timerMode = (GPTIMER_CTRCTL_CM_DOWN | GPTIMER_CTRCTL_REPEAT_REPEAT_1)
};

Timer_PWMConfig PWMTimerPWMConfig =
{
 .index = PB4INDEX,
 .iomuxMode = (IOMUX_PINCM_PC_CONNECTED | IOMUX_MODE4),
 .ccr = 0,
 .ccpd = GPTIMER_CCPD_C0CCP0_OUTPUT,
 .ccctl = GPTIMER_CCCTL_01_COC_COMPARE,
 .octl = GPTIMER_OCTL_01_CCPO_FUNCVAL,
 .ccact = (GPTIMER_CCACT_01_CDACT_CCP_LOW | GPTIMER_CCACT_01_LACT_CCP_HIGH),
 .duty = 0,
};

uint32_t ClockFrequency = 32000000;
uint32_t TimerClock;



void ShowNote(uint32_t frequency)
{
    const char *label;
    switch (frequency) {
        case NOTE_D4:
            label = "D4";
            break;

        case NOTE_E4:
            label = "E4";
            break;

        case NOTE_G4:
            label = "G4";
            break;

        case NOTE_A4:
            label = "A4";
            break;

        case NOTE_B4:
            label = "B4";
            break;

        case NOTE_D5:
            label = "D5";
            break;

        case NOTE_E5:
            label = "E5";
            break;

        case 0:
            label = "Rest";
            break;

        default:
            label = "?";
            break;
    }
    LCD_FillRect(104, 1, 24, 8, UVA_NAVY);
    for (uint32_t i = 0; label[i] != '\0'; i++) {
        LCD_DrawChar(104 + 6 * i, 1, label[i], LCD_WHITE, UVA_NAVY, 1);
    }
}

void ShowLyric(const char *text)
{
    //mathh to center the text
    uint32_t length = strlen(text);
    uint8_t size = (length <= 10U) ? 2U : 1U;
    int16_t width = (int16_t)(length * 6U * size);
    int16_t x = (128 - width) / 2;

    //clear previous
    LCD_FillRect(0, 110, 128, 18, UVA_NAVY);
    //write next one big
    for (uint32_t i = 0; i < length; i++) {
        LCD_DrawChar(x, 111, text[i], LCD_WHITE, UVA_NAVY, size);
        x += 6 * size;
    }
}

void PlayNote(uint32_t frequency, uint32_t duration_ms){
    //show note
    ShowNote(frequency);

    //be silent on 0
    if(frequency ==0){
        PWMTimerPWMConfig.duty = 0;
        UpdateDutyCycle(PWM_TIMER, &PWMTimerPWMConfig);
    }
    else{
        uint32_t ticks = TimerClock / frequency;
        PWMTimerConfig.period = ticks -1;
        PWMTimerPWMConfig.duty = ticks / 2;
        InitializeTimerCompare(PWM_TIMER, &PWMTimerConfig);
        PWM_TIMER->COUNTERREGS.CTR = PWMTimerConfig.period;

        UpdateDutyCycle(PWM_TIMER, &PWMTimerPWMConfig);
        EnableTimer(PWM_TIMER);
    }
    
    //delay it using builtin function
    ClockDelay_1ms(duration_ms);

    // Turn off the buzzer after the note is played
    PWMTimerPWMConfig.duty = 0;
    UpdateDutyCycle(PWM_TIMER, &PWMTimerPWMConfig);

    //have delay between notes
    ClockDelay_1ms(20);


}



int main(void)
{
    uint32_t ScalingFactor;

    InitializeLaunchpad(ClockFrequency);

    LCD_Init();
    // The bitmap stays in flash; the LCD retains it while only text bands update.
    LCD_DrawBitmap(0, 127, uvaBackground, 128, 128);
    const char *title = "Good Old Song";
    for (uint32_t i = 0; title[i] != '\0'; i++) {
        LCD_DrawChar(1 + 6 * i, 1, title[i], LCD_WHITE, UVA_NAVY, 1);
    }

    // Configure Timer A1 to generate the tone on the buzzer.
    ScalingFactor = (PWMTimerClockConfig.divideRatio + 1) * (PWMTimerClockConfig.prescale + 1);
    TimerClock = ClockFrequency / ScalingFactor;
    PWMTimerConfig.period  = TimerClock / TONE_FREQUENCY;   
    PWMTimerPWMConfig.duty = PWMTimerConfig.period / 2;    

    InitializeTimerClock(PWM_TIMER, &PWMTimerClockConfig);
    InitializeTimerCompare(PWM_TIMER, &PWMTimerConfig);
    InitializeTimerPWM(PWM_TIMER, &PWMTimerPWMConfig);
    EnableTimer(PWM_TIMER);

    // // Configure Timer G8 to interrupt every BEEP_TIME_US to toggle the tone.
    // __disable_irq();
    // ScalingFactor = (DelayTimerClockConfig.divideRatio + 1) * (DelayTimerClockConfig.prescale + 1);
    // DelayTimerConfig.period = (ClockFrequency / ScalingFactor) / 1000000 * BEEP_TIME_US;
    // InitializeTimerClock(DELAY_TIMER, &DelayTimerClockConfig);
    // InitializeTimerCompare(DELAY_TIMER, &DelayTimerConfig);
    // InitializeTimerInterrupt(DELAY_TIMER, &DelayTimerInterruptConfig);
    // EnableTimer(DELAY_TIMER);
    // __enable_irq();

    // while (1) {
    //     __NOP(); // wait for interrupt
    // }

    while (1) {
        for (uint32_t i = 0; i < MELODY_LENGTH; i++) {
            ShowLyric(lyrics[i]);
            PlayNote(
                melody[i].frequency,
                melody[i].durationMs
            );
        }
    }

    return 0;
}


void TimerG8CallbackFunction(void *CallbackObject)
{
    static uint8_t on = 1;

    if (DELAY_TIMER->CPU_INT.IIDX == GPTIMER_CPU_INT_IIDX_STAT_Z) {
        on = !on;
        PWMTimerPWMConfig.duty = on ? (PWMTimerConfig.period / 2) : 0;
        UpdateDutyCycle(PWM_TIMER, &PWMTimerPWMConfig);
    }
}
