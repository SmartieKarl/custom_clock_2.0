#define USER_SETUP_INFO "custom_clock_user_setup"

/*
TFT/LCD SCREEN CONFIG FILE DO NOT REMOVE
*/

// Put this file in the same directory of User_Setup_Select.h and add the following line to the afformentioned file:
// #include <custom_clock_user_setup.h>
// Comment all other user setup include statements.

#define ST7796_DRIVER
//#define ILI9488_DRIVER // WARNING: Do not connect ILI9488 display SDO to MISO if other devices share the SPI bus (TFT SDO does NOT tristate when CS is high)


#define SCREEN_WIDTH 480
#define SCREEN_HEIGHT 320

#define TFT_MISO 13 // Automatically assigned with ESP8266 if not defined
#define TFT_MOSI 11 // Automatically assigned with ESP8266 if not defined
#define TFT_SCLK 12 // Automatically assigned with ESP8266 if not defined

#define TFT_CS 9 // Chip select control pin
#define TFT_DC 10  // Data Command control pin
#define TFT_RST 8 // Reset pin

//#define TFT_BL 38 // LED back-light

#define TOUCH_CS 4 // Chip select pin (T_CS) of touch screen

#define SPI_FREQUENCY 60000000

#define SPI_READ_FREQUENCY 20000000

// The XPT2046 requires a lower SPI clock rate of 2.5MHz so we define that here:
#define SPI_TOUCH_FREQUENCY 2500000

// The ESP32 has 2 free SPI ports i.e. VSPI and HSPI, the VSPI is the default.
// If the VSPI port is in use and pins are not accessible (e.g. TTGO T-Beam)
// then uncomment the following line:
#define USE_HSPI_PORT // NEEDED FOR IT TO WORK

//#define USE_DMA_TO_TFT // To make display flush calls non-blocking

// Comment out the #defines below with // to stop that font being loaded
// The ESP8366 and ESP32 have plenty of memory so commenting out fonts is not
// normally necessary. If all fonts are loaded the extra FLASH space required is
// about 17Kbytes. To save FLASH space only enable the fonts you need!

#define LOAD_GLCD   // Font 1. Original Adafruit 8 pixel font needs ~1820 bytes in FLASH
//#define LOAD_FONT2  // Font 2. Small 16 pixel high font, needs ~3534 bytes in FLASH, 96 characters
//#define LOAD_FONT4  // Font 4. Medium 26 pixel high font, needs ~5848 bytes in FLASH, 96 characters
//#define LOAD_FONT6  // Font 6. Large 48 pixel font, needs ~2666 bytes in FLASH, only characters 1234567890:-.apm
#define LOAD_FONT7  // Font 7. 7 segment 48 pixel font, needs ~2438 bytes in FLASH, only characters 1234567890:-.
//#define LOAD_FONT8  // Font 8. Large 75 pixel font needs ~3256 bytes in FLASH, only characters 1234567890:-.
//#define LOAD_FONT8N // Font 8. Alternative to Font 8 above, slightly narrower, so 3 digits fit a 160 pixel TFT
//#define LOAD_GFXFF  // FreeFonts. Include access to the 48 Adafruit_GFX free fonts FF1 to FF48 and custom fonts

// Comment out the #define below to stop the SPIFFS filing system and smooth font code being loaded
// this will save ~20kbytes of FLASH
//#define SMOOTH_FONT