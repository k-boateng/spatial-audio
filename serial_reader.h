#pragma once
#include <string>
#include <windows.h>

// Simple Windows serial port reader. Opens a COM port, reads lines
// terminated by '\n', and exposes them via readLine().
class SerialReader {
public:
    SerialReader();
    ~SerialReader();

    SerialReader(const SerialReader&) = delete;
    SerialReader& operator=(const SerialReader&) = delete;


    bool open(const std::string& portName, int baudRate);

    void close();

    // Read one line (terminated by '\n'). Blocks until a line is available
    // or the read times out (in which case returns false).
    // The newline and any trailing '\r' are stripped from `outLine`.
    bool readLine(std::string& outLine);

    bool isOpen() const { return handle != INVALID_HANDLE_VALUE; }

private:
    HANDLE handle = INVALID_HANDLE_VALUE;
    std::string buffer;  // accumulates bytes until a newline arrives
};