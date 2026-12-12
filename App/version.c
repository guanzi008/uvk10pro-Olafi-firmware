
#ifdef VERSION_STRING
    #define VER     " "VERSION_STRING
#else
    #define VER     ""
#endif

#ifdef ENABLE_FEAT_F4HWN
    const char Version[]         = AUTHOR_STRING_2 " " VERSION_STRING_2;
    /* Keep the upstream serial identity and EEPROM schema version compatible. */
#if defined(ENABLE_OLAFI)
    const char DisplayVersion[]  = OLAFI_NAME " " OLAFI_VERSION;
#elif defined(ENABLE_K10)
    const char DisplayVersion[]  = "TonTo " TONTO_VERSION;
#else
    const char DisplayVersion[]  = AUTHOR_STRING_2 " " DISPLAY_VERSION_STRING_2;
#endif
    const char Edition[]         = EDITION_STRING;
    const char BuildDate[]       = __DATE__;
    const char BuildTime[]       = __TIME__;
    const char BuildCommit[]     = BUILD_COMMIT;
#else
    const char Version[]      = AUTHOR_STRING VER;
#endif

const char UART_Version[] = "UV-K5 Firmware, " AUTHOR_STRING VER "\r\n";
