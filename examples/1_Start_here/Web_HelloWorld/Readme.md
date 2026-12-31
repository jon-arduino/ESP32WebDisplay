# Web_HelloWorld
Set WIFI_SSID/WIFI_PASS, upload, open the URL shown on Serial. Needs libraries: ESP32PhoneDisplay, ESPAsyncWebServer (the [ESP32Async](https://github.com/ESP32Async/ESPAsyncWebServer) fork), AsyncTCP, Adafruit GFX.
To show the same picture on a browser and an iPhone at once, see the `Web_Multi_...` examples.
Tip: `http://esp32-display.local/?flush=50` changes the idle auto-present time (ms); `?buttons=1` shows placeholder buttons before the sketch names any; `?debug` shows stats.
