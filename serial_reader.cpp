#include "serial_reader.h"
#include <cstdio>

SerialReader::SerialReader() = default;

SerialReader::~SerialReader() {
    close();
}

bool SerialReader::open(const std::string& portName, int baudRate) {
    close();  // in case already open

    // For COM ports >= 10, the \\.\ prefix is required.
    // Add it if the caller didn't.
    std::string fullName = portName;
    if (fullName.substr(0, 4) != "\\\\.\\") {
        fullName = "\\\\.\\" + fullName;
    }

    handle = CreateFileA(
        fullName.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        0,              // no sharing
        nullptr,        // default security
        OPEN_EXISTING,
        0,              // no special attributes (not overlapped)
        nullptr
    );

    if (handle == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        std::fprintf(stderr, "CreateFileA failed for %s (error %lu)\n",
                     fullName.c_str(), err);
        return false;
    }

    // Configure port parameters
    DCB dcb = {};
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(handle, &dcb)) {
        std::fprintf(stderr, "GetCommState failed\n");
        close();
        return false;
    }
    dcb.BaudRate = baudRate;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fParity = FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    dcb.fRtsControl = RTS_CONTROL_ENABLE;
    dcb.fInX = FALSE;
    dcb.fOutX = FALSE;
    if (!SetCommState(handle, &dcb)) {
        std::fprintf(stderr, "SetCommState failed\n");
        close();
        return false;
    }

    // Configure timeouts: ReadFile returns after 50 ms even if no data
    COMMTIMEOUTS timeouts = {};
    timeouts.ReadIntervalTimeout = 10;          // max ms between bytes
    timeouts.ReadTotalTimeoutConstant = 50;     // fixed timeout per read
    timeouts.ReadTotalTimeoutMultiplier = 0;
    timeouts.WriteTotalTimeoutConstant = 50;
    timeouts.WriteTotalTimeoutMultiplier = 0;
    if (!SetCommTimeouts(handle, &timeouts)) {
        std::fprintf(stderr, "SetCommTimeouts failed\n");
        close();
        return false;
    }

    // Clear any stale data in the port's buffers
    PurgeComm(handle, PURGE_RXCLEAR | PURGE_TXCLEAR);

    return true;
}

void SerialReader::close() {
    if (handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
        handle = INVALID_HANDLE_VALUE;
    }
    buffer.clear();
}

bool SerialReader::readLine(std::string& outLine) {
    if (handle == INVALID_HANDLE_VALUE) return false;

    // First, check if there's already a complete line in the buffer
    auto extractLine = [&]() -> bool {
        std::size_t nl = buffer.find('\n');
        if (nl == std::string::npos) return false;
        outLine = buffer.substr(0, nl);
        // strip trailing \r if present (Arduino uses \r\n by default)
        if (!outLine.empty() && outLine.back() == '\r') outLine.pop_back();
        buffer.erase(0, nl + 1);
        return true;
    };

    if (extractLine()) return true;

    // Otherwise read more bytes
    char chunk[256];
    DWORD bytesRead = 0;
    if (!ReadFile(handle, chunk, sizeof(chunk), &bytesRead, nullptr)) {
        std::fprintf(stderr, "ReadFile failed\n");
        return false;
    }
    if (bytesRead == 0) return false;  // timeout, no data

    buffer.append(chunk, bytesRead);
    return extractLine();
}